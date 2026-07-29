#include "brostu.h"

#include <dispatch/path.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <limits>
#include <sstream>
#include <system_error>

namespace brostu {
namespace {

constexpr std::size_t kMaxCachedSdkLogEvents = 4096;

std::string PathToUtf8String(const dispatch::path::Path &path) {
  return dispatch::path::ToUtf8(path);
}

String FromUtf8(const char *data, std::size_t len) {
  if (!data || len == 0) {
    return {};
  }
  return StringFromUtf8(std::string_view(data, len));
}

std::string NormalizeInitResponseJson(std::string_view json) {
  rapidjson::Document doc;
  if (doc.Parse(json.data(), json.size()).HasParseError() || !doc.IsObject()) {
    return {};
  }

  auto &allocator = doc.GetAllocator();
  auto reqId = doc.FindMember("reqId");
  if (reqId != doc.MemberEnd() && !reqId->value.IsString()) {
    rapidjson::StringBuffer valueBuffer;
    rapidjson::Writer<rapidjson::StringBuffer> valueWriter(valueBuffer);
    reqId->value.Accept(valueWriter);
    reqId->value.SetString(valueBuffer.GetString(), valueBuffer.GetSize(),
                           allocator);
  }

  rapidjson::StringBuffer buffer;
  rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
  doc.Accept(writer);
  return std::string(buffer.GetString(), buffer.GetSize());
}

bool IsSuccessCode(int32_t code) {
  return BroSDK::IsOkCode(code) || BroSDK::IsDoneCode(code) ||
         BroSDK::IsReqIdCode(code);
}

bool FallbackIsErrorCode(int32_t code) {
  return code < 0;
}

bool FallbackIsWarnCode(int32_t code) {
  return code > 0x64 && code < 0xFF;
}

bool FallbackIsReqIdCode(int32_t code) {
  return code > 0x186A0 && code < 0x7FFFFFFF;
}

bool FallbackIsOkCode(int32_t code) {
  return code == 0;
}

bool FallbackIsDoneCode(int32_t code) {
  return code == 1;
}

bool IsInitTerminalEvent(const std::string &type) {
  return type == "sdk-init-success" || type == "sdk-init-failed";
}

bool IsInitSuccessType(const std::string &type) {
  return type.empty() || type == "sdk-init-success";
}

std::string TrimCopy(std::string value) {
  const auto isSpace = [](unsigned char ch) { return std::isspace(ch) != 0; };
  value.erase(value.begin(),
              std::find_if(value.begin(), value.end(), [&](char ch) {
                return !isSpace(static_cast<unsigned char>(ch));
              }));
  value.erase(std::find_if(value.rbegin(), value.rend(),
                           [&](char ch) {
                             return !isSpace(static_cast<unsigned char>(ch));
                           })
                  .base(),
              value.end());
  return value;
}

std::string LastSdkLibraryLoadError() {
#if defined(_WIN32) || defined(_WIN64)
  const DWORD code = GetLastError();
  if (code == ERROR_SUCCESS) {
    return {};
  }
  std::ostringstream oss;
  oss << std::system_category().message(static_cast<int>(code))
      << " (GetLastError=" << code << ')';
  return oss.str();
#else
  const char *error = dlerror();
  return error && *error ? std::string(error) : std::string{};
#endif
}

std::string ExtractTopLevelString(std::string_view json, const char *name) {
  if (json.empty() || !name || !*name) {
    return {};
  }

  rapidjson::Document doc;
  if (doc.Parse(json.data(), json.size()).HasParseError() || !doc.IsObject()) {
    return {};
  }

  const auto it = doc.FindMember(name);
  if (it == doc.MemberEnd() || !it->value.IsString()) {
    return {};
  }
  return std::string(it->value.GetString(), it->value.GetStringLength());
}

std::string ExtractUserSigFromResponse(std::string_view json) {
  if (json.empty()) {
    return {};
  }

  rapidjson::Document doc;
  if (doc.Parse(json.data(), json.size()).HasParseError() || !doc.IsObject()) {
    return {};
  }

  auto readUserSig = [](const rapidjson::Value &object) -> std::string {
    if (!object.IsObject()) {
      return {};
    }
    const auto it = object.FindMember("userSig");
    if (it == object.MemberEnd() || !it->value.IsString()) {
      return {};
    }
    return {it->value.GetString(), it->value.GetStringLength()};
  };

  std::string userSig = readUserSig(doc);
  if (!userSig.empty()) {
    return userSig;
  }

  const auto data = doc.FindMember("data");
  if (data == doc.MemberEnd()) {
    return {};
  }
  return readUserSig(data->value);
}

void AddStringMember(rapidjson::Value &object, const char *name,
                     const std::string &value,
                     rapidjson::Document::AllocatorType &allocator) {
  object.AddMember(
      rapidjson::Value(name, allocator),
      rapidjson::Value(value.c_str(),
                       static_cast<rapidjson::SizeType>(value.size()),
                       allocator),
      allocator);
}

std::string JsonToString(const rapidjson::Value &value) {
  rapidjson::StringBuffer buffer;
  rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
  value.Accept(writer);
  return std::string(buffer.GetString(), buffer.GetSize());
}

std::string BuildGetUserSigJson(const BroSDK::SDKInit &init) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  if (!init.apiKey.empty()) {
    AddStringMember(doc, "apiKey", ToUtf8String(init.apiKey), allocator);
  }
  if (!init.sdkApiUrl.empty()) {
    AddStringMember(doc, "sdkApiUrl", ToUtf8String(init.sdkApiUrl), allocator);
  }
  return JsonToString(doc);
}

bool ReadJsonInt(const rapidjson::Value &value, int *out) {
  if (!out) {
    return false;
  }
  if (value.IsInt()) {
    *out = value.GetInt();
    return true;
  }
  if (value.IsUint()) {
    const auto parsed = value.GetUint();
    if (parsed <= static_cast<unsigned>(std::numeric_limits<int>::max())) {
      *out = static_cast<int>(parsed);
      return true;
    }
  }
  if (value.IsString()) {
    try {
      std::size_t consumed = 0;
      const std::string text(value.GetString(), value.GetStringLength());
      const int parsed = std::stoi(text, &consumed);
      if (consumed == text.size()) {
        *out = parsed;
        return true;
      }
    } catch (...) {
      return false;
    }
  }
  return false;
}

std::string ReadJsonString(const rapidjson::Value &object, const char *name) {
  if (!object.IsObject() || !name || !*name) {
    return {};
  }
  const auto it = object.FindMember(name);
  if (it == object.MemberEnd() || !it->value.IsString()) {
    return {};
  }
  return {it->value.GetString(), it->value.GetStringLength()};
}

std::string NormalizeBrowserCoreType(std::string type) {
  std::transform(type.begin(), type.end(), type.begin(),
                 [](unsigned char ch) {
                   return static_cast<char>(std::tolower(ch));
                 });
  if (type.empty() || type == "chrome" || type == "chromium" ||
      type == "yunbrowser" || type == "googlechrome") {
    return "chrome";
  }
  if (type == "broium") {
    return "broium";
  }
  return type;
}

void AddSupportedBrowserCore(BroSDK::InitResponse *response,
                             std::string type, int major,
                             std::string md5 = {}) {
  if (!response || major <= 0) {
    return;
  }
  type = NormalizeBrowserCoreType(std::move(type));
  md5 = TrimCopy(std::move(md5));
  const auto coreIt =
      std::find_if(response->brwSupportedCores.begin(),
                   response->brwSupportedCores.end(),
                   [&](const BroSDK::InitResponse::BrowserCore &core) {
                     return core.major == major && core.type == type;
                   });
  if (coreIt == response->brwSupportedCores.end()) {
    BroSDK::InitResponse::BrowserCore core;
    core.type = std::move(type);
    core.md5 = std::move(md5);
    core.major = major;
    response->brwSupportedCores.push_back(std::move(core));
  } else if (!md5.empty()) {
    coreIt->md5 = std::move(md5);
  }
  if (std::find(response->brwSupportedMajors.begin(),
                response->brwSupportedMajors.end(),
                major) == response->brwSupportedMajors.end()) {
    response->brwSupportedMajors.push_back(major);
  }
}

void AddInstalledBrowserCore(BroSDK::InitResponse *response, std::string type,
                             int major, std::string md5 = {}) {
  if (!response || major <= 0) {
    return;
  }
  type = NormalizeBrowserCoreType(std::move(type));
  md5 = TrimCopy(std::move(md5));
  const auto coreIt =
      std::find_if(response->brwLoadedCores.begin(),
                   response->brwLoadedCores.end(),
                   [&](const BroSDK::InitResponse::BrowserCore &core) {
                     return core.major == major && core.type == type;
                   });
  if (coreIt == response->brwLoadedCores.end()) {
    BroSDK::InitResponse::BrowserCore core;
    core.type = std::move(type);
    core.md5 = std::move(md5);
    core.major = major;
    response->brwLoadedCores.push_back(std::move(core));
  } else if (!md5.empty()) {
    coreIt->md5 = std::move(md5);
  }
}

String FormatSdkCode(int32_t code) {
  return Format("{} ({})", BroSDK::ErrorString(code), code);
}

void ApplyInitResponseToResult(BroSDK::Result *result) {
  if (!result || result->response.empty()) {
    return;
  }

  String parseError;
  BroSDK::InitResponse response;
  if (!BroSDK::ParseInitResponseJson(result->response, &response, &parseError)) {
    result->ok = false;
    result->message = parseError.empty() ? String("failed to parse init response.")
                                         : parseError;
    return;
  }

  result->initResponse = response;
  result->code = response.code;
  result->ok = BroSDK::IsOkCode(result->code) &&
               IsInitSuccessType(response.type.Utf8());
  if (!response.message.empty()) {
    result->message = response.message;
  } else if (result->ok) {
    result->message = "brosdk initialized.";
  } else {
    result->message = "brosdk initialization failed.";
  }
}

BroSDK::Result BuildCallbackResult(int32_t code, const char *data,
                                   std::size_t len) {
  BroSDK::Result result;
  result.code = code;
  result.response = FromUtf8(data, len);
  result.ok = !BroSDK::IsErrorCode(code);

  std::string payload;
  if (data && len > 0) {
    payload.assign(data, len);
  }
  std::string message = ExtractTopLevelString(payload, "msg");
  if (message.empty())
    message = ExtractTopLevelString(payload, "message");
  if (message.empty())
    message = ExtractTopLevelString(payload, "errorMessage");
  if (message.empty())
    message = ExtractTopLevelString(payload, "error");
  if (message.empty())
    message = ExtractTopLevelString(payload, "reason");
  if (!message.empty()) {
    result.message = StringFromUtf8(message);
  } else {
    result.message = result.ok ? String("brosdk event received.")
                               : FormatSdkCode(code);
  }

  if (!data || len == 0) {
    return result;
  }

  if (IsInitTerminalEvent(ExtractTopLevelString(payload, "type"))) {
    ApplyInitResponseToResult(&result);
  }
  return result;
}

} // namespace

BroSDK::~BroSDK() noexcept {
  try {
    ClearEventHandlers();
  } catch (...) {
  }
  try {
    Shutdown();
  } catch (...) {
  }
  try {
    UnloadSdkLibrary();
  } catch (...) {
  }
}

BroSDK &BroSDK::Get() {
  static BroSDK instance;
  return instance;
}

bool BroSDK::IsErrorCode(int32_t code) {
  BroSDK &self = Get();
  std::lock_guard<std::mutex> lock(self.mutex_);
  return self.fns_.is_error ? self.fns_.is_error(code)
                            : FallbackIsErrorCode(code);
}

bool BroSDK::IsWarnCode(int32_t code) {
  BroSDK &self = Get();
  std::lock_guard<std::mutex> lock(self.mutex_);
  return self.fns_.is_warn ? self.fns_.is_warn(code) : FallbackIsWarnCode(code);
}

bool BroSDK::IsOkCode(int32_t code) {
  BroSDK &self = Get();
  std::lock_guard<std::mutex> lock(self.mutex_);
  return self.fns_.is_ok ? self.fns_.is_ok(code) : FallbackIsOkCode(code);
}

bool BroSDK::IsDoneCode(int32_t code) {
  BroSDK &self = Get();
  std::lock_guard<std::mutex> lock(self.mutex_);
  return self.fns_.is_done ? self.fns_.is_done(code)
                           : FallbackIsDoneCode(code);
}

bool BroSDK::IsReqIdCode(int32_t code) {
  BroSDK &self = Get();
  std::lock_guard<std::mutex> lock(self.mutex_);
  return self.fns_.is_reqid ? self.fns_.is_reqid(code)
                            : FallbackIsReqIdCode(code);
}

String BroSDK::ErrorString(int32_t code) {
  BroSDK &self = Get();
  std::lock_guard<std::mutex> lock(self.mutex_);
  const char *message =
      self.fns_.error_string ? self.fns_.error_string(code) : nullptr;
  if (message && *message) {
    return StringFromUtf8(message);
  }
  if (FallbackIsReqIdCode(code)) {
    return "request ID";
  }
  if (FallbackIsDoneCode(code)) {
    return "done";
  }
  if (FallbackIsOkCode(code)) {
    return "ok";
  }
  return "brosdk call failed";
}

String BroSDK::ErrorName(int32_t code) {
  BroSDK &self = Get();
  std::lock_guard<std::mutex> lock(self.mutex_);
  const char *name = self.fns_.error_name ? self.fns_.error_name(code) : nullptr;
  if (name && *name) {
    return StringFromUtf8(name);
  }
  if (FallbackIsReqIdCode(code)) {
    return "TREQID";
  }
  if (FallbackIsDoneCode(code)) {
    return "DONE";
  }
  if (FallbackIsOkCode(code)) {
    return "OK";
  }
  return "UNKNOWN";
}

String BroSDK::EventName(int32_t code) {
  BroSDK &self = Get();
  std::lock_guard<std::mutex> lock(self.mutex_);
  const char *name = self.fns_.event_name ? self.fns_.event_name(code) : nullptr;
  if (name && *name) {
    return StringFromUtf8(name);
  }
  return {};
}

bool BroSDK::LoadSdkLibrary(const dispatch::path::Path &path, Result *result) {
  std::lock_guard<std::mutex> lock(mutex_);
  const dispatch::path::Path normalized = path.lexically_normal();
  if (sdk_library_) {
    const bool sameLibrary = sdk_library_path_ == normalized;
    if (!sameLibrary && result) {
      result->ok = false;
      result->code = -1;
      result->message =
          Format("brosdk library already loaded from {}.",
                 Config::PathToString(sdk_library_path_));
      result->response.clear();
    }
    return sameLibrary;
  }
  if (normalized.empty()) {
    if (result) {
      result->ok = false;
      result->code = -1;
      result->message = "brosdk library path is empty.";
      result->response.clear();
    }
    return false;
  }

#if defined(_WIN32) || defined(_WIN64)
  sdk_library_ = reinterpret_cast<void *>(
      LoadLibraryW(dispatch::path::NativeWide(normalized).c_str()));
#else
  const std::string nativePath = dispatch::path::NativeString(normalized);
  sdk_library_ = dlopen(nativePath.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
  if (!sdk_library_) {
    if (result) {
      result->ok = false;
      result->code = -1;
      const std::string error = LastSdkLibraryLoadError();
      result->message =
          Format("failed to load brosdk library: {}{}{}.",
                 Config::PathToString(normalized),
                 error.empty() ? "" : " - ", StringFromUtf8(error));
      result->response.clear();
    }
    return false;
  }

#define BROSTU_LOAD_SDK_SYMBOL(member, type, name)                            \
  fns_.member = reinterpret_cast<type>(ResolveSdkSymbol(name));               \
  if (!fns_.member) {                                                         \
    if (result) {                                                             \
      result->ok = false;                                                     \
      result->code = -1;                                                      \
      result->message = Format("missing brosdk symbol: {}.", name);           \
      result->response.clear();                                               \
    }                                                                         \
    UnloadSdkLibraryLocked();                                                 \
    return false;                                                             \
  }

  BROSTU_LOAD_SDK_SYMBOL(init_cpp, Fns::sdk_init_cpp_t, "sdk_init_cpp")
  BROSTU_LOAD_SDK_SYMBOL(init, Fns::sdk_init_t, "sdk_init")
  BROSTU_LOAD_SDK_SYMBOL(init_async, Fns::sdk_init_async_t, "sdk_init_async")
  fns_.get_user_sig = reinterpret_cast<Fns::sdk_get_user_sig_t>(
      ResolveSdkSymbol("sdk_get_user_sig"));
  fns_.cookies_health_check = reinterpret_cast<Fns::sdk_sync_json_t>(
      ResolveSdkSymbol("sdk_cookies_health_check"));
  BROSTU_LOAD_SDK_SYMBOL(register_log_cb, Fns::sdk_register_log_cb_t,
                         "sdk_register_log_cb")
  BROSTU_LOAD_SDK_SYMBOL(free_fn, Fns::sdk_free_t, "sdk_free")
  fns_.error_name =
      reinterpret_cast<Fns::sdk_error_name_t>(ResolveSdkSymbol("sdk_error_name"));
  BROSTU_LOAD_SDK_SYMBOL(error_string, Fns::sdk_error_string_t,
                         "sdk_error_string")
  fns_.event_name =
      reinterpret_cast<Fns::sdk_event_name_t>(ResolveSdkSymbol("sdk_event_name"));
  BROSTU_LOAD_SDK_SYMBOL(is_error, Fns::sdk_is_code_t, "sdk_is_error")
  BROSTU_LOAD_SDK_SYMBOL(is_warn, Fns::sdk_is_code_t, "sdk_is_warn")
  BROSTU_LOAD_SDK_SYMBOL(is_reqid, Fns::sdk_is_code_t, "sdk_is_reqid")
  BROSTU_LOAD_SDK_SYMBOL(is_ok, Fns::sdk_is_code_t, "sdk_is_ok")
  BROSTU_LOAD_SDK_SYMBOL(is_done, Fns::sdk_is_code_t, "sdk_is_done")
#undef BROSTU_LOAD_SDK_SYMBOL

  sdk_library_path_ = normalized;
  return fns_.valid();
}

void BroSDK::UnloadSdkLibrary() {
  std::lock_guard<std::mutex> lock(mutex_);
  UnloadSdkLibraryLocked();
}

void BroSDK::UnloadSdkLibraryLocked() {
  sdk_ = nullptr;
  fns_ = Fns{};
  if (sdk_library_) {
#if defined(_WIN32) || defined(_WIN64)
    FreeLibrary(reinterpret_cast<HMODULE>(sdk_library_));
#else
    dlclose(sdk_library_);
#endif
    sdk_library_ = nullptr;
  }
  sdk_library_path_.clear();
}

void *BroSDK::ResolveSdkSymbol(const char *name) const {
  if (!sdk_library_ || !name || !*name) {
    return nullptr;
  }
#if defined(_WIN32) || defined(_WIN64)
  return reinterpret_cast<void *>(
      GetProcAddress(reinterpret_cast<HMODULE>(sdk_library_), name));
#else
  return dlsym(sdk_library_, name);
#endif
}

void BroSDK::ClearEventHandlers() {
  std::lock_guard<std::mutex> lock(mutex_);
  initResultHandler_ = nullptr;
  resultEventHandler_ = nullptr;
  logEventHandler_ = nullptr;
  cachedLogEvents_.clear();
}

void BroSDK::SDKFree(void *ptr) const {
  if (ptr && fns_.free_fn) {
    fns_.free_fn(ptr);
  }
}

bool BroSDK::EnsureSdk(Result *result) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (sdk_) {
      return true;
    }
  }

  if (!fns_.init_cpp) {
    const SDKInit init = Config::Get().GetSDKInit();
    if (!LoadSdkLibrary(init.sdkLibraryPath, result)) {
      return false;
    }
  }

  sdk_handle_t handle = nullptr;
  const int32_t code = fns_.init_cpp(&handle);
  if (!FillCodeResult(code, "brosdk C++ interface acquired.", result)) {
    ResetInitializationState();
    return false;
  }

  auto *sdk = static_cast<ISDK *>(handle);
  if (!sdk) {
    if (result) {
      result->ok = false;
      result->code = -1;
      result->message = "brosdk C++ interface is unavailable.";
      result->response.clear();
    }
    ResetInitializationState();
    return false;
  }

  std::lock_guard<std::mutex> lock(mutex_);
  sdk_ = sdk;
  return true;
}

bool BroSDK::ResolveInitUserSigForLoadedSdk(SDKInit *init, Result *result) {
  if (!init || !init->userSig.empty() || init->apiKey.empty()) {
    return true;
  }
#if ENABLE_BROSDK_V2
  (void)result;
  return true;
#else
  if (!fns_.get_user_sig) {
    if (result) {
      result->ok = false;
      result->code = -1;
      result->message =
          "loaded brosdk v1 library does not export sdk_get_user_sig.";
      result->response.clear();
      result->initResponse = InitResponse{};
    }
    return false;
  }

  const std::string requestJson = BuildGetUserSigJson(*init);
  if (requestJson.empty()) {
    if (result) {
      result->ok = false;
      result->code = -1;
      result->message = "failed to serialize getUserSig request.";
      result->response.clear();
      result->initResponse = InitResponse{};
    }
    return false;
  }

  char *responseData = nullptr;
  std::size_t responseLen = 0;
  const int32_t code = fns_.get_user_sig(requestJson.data(),
                                         requestJson.size(), &responseData,
                                         &responseLen);

  Result sigResult;
  const bool ok = FillBufferResult(code, responseData, responseLen,
                                   "userSig acquired.", &sigResult);
  if (responseData) {
    SDKFree(responseData);
  }

  const std::string responseJson = sigResult.response.Utf8();
  const std::string userSig = ok ? ExtractUserSigFromResponse(responseJson)
                                 : std::string();
  if (!ok || userSig.empty()) {
    if (result) {
      *result = sigResult;
      result->ok = false;
      if (ok) {
        result->code = -1;
        result->response = sigResult.response;
        result->message =
            "sdk_get_user_sig response does not contain data.userSig.";
      } else if (sigResult.message.empty()) {
        result->message =
            "failed to acquire userSig before brosdk v1 initialization.";
      }
      result->initResponse = InitResponse{};
    }
    return false;
  }

  init->userSig =
      StringFromUtf8(std::string_view(userSig.data(), userSig.size()));
  return true;
#endif
}
bool BroSDK::IsInitialized() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return initialized_;
}
bool BroSDK::IsInitializing() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return initializing_;
}

BroSDK::InitResponse BroSDK::GetCachedInitResponse() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return cachedInitResponse_;
}

String BroSDK::GetCachedInitResponseJson() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return cachedInitResponseJson_;
}

std::vector<BroSDK::InitResponse::BrowserCore>
BroSDK::GetSupportedBrowserCores() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return cachedInitResponse_.brwSupportedCores;
}

std::vector<BroSDK::InitResponse::BrowserCore>
BroSDK::GetInstalledBrowserCores() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return cachedInitResponse_.brwLoadedCores;
}

std::vector<int> BroSDK::GetSupportedBrowserMajors() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return cachedInitResponse_.brwSupportedMajors;
}

bool BroSDK::Initialize(const SDKInit &init, Result *result) {
  Result localResult;
  Result &out = result ? *result : localResult;

  if (!LoadSdkLibrary(init.sdkLibraryPath, &out)) {
    return false;
  }

  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (initialized_) {
      out.ok = true;
      out.code = 0;
      out.message = "brosdk is already initialized.";
      out.response = cachedInitResponseJson_;
      out.initResponse = cachedInitResponse_;
      return true;
    }
  }

  SDKInit resolvedInit = init;
  if (!ResolveInitUserSigForLoadedSdk(&resolvedInit, &out)) {
    ResetInitializationState();
    return false;
  }

  const std::string requestJson = BuildInitJson(resolvedInit);
  if (requestJson.empty()) {
    out.ok = false;
    out.code = -1;
    out.message = "failed to serialize SDK init request.";
    out.response.clear();
    out.initResponse = InitResponse{};
    ResetInitializationState();
    return false;
  }

  RegisterNativeLogCallback(nullptr);

  sdk_handle_t handle = nullptr;
  char *responseData = nullptr;
  std::size_t responseLen = 0;
  const int32_t code =
      fns_.init(&handle, requestJson.data(), requestJson.size(), &responseData,
                &responseLen);

  bool ok = FillBufferResult(code, responseData, responseLen,
                             "brosdk initialized.", &out);
  if (ok) {
    ApplyInitResponseToResult(&out);
    ok = out.ok;
  }
  if (responseData) {
    SDKFree(responseData);
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    sdk_ = ok ? static_cast<ISDK *>(handle) : nullptr;
    initialized_ = ok;
    initializing_ = false;
    if (ok) {
      CacheInitResponseLocked(out);
    } else {
      ResetInitializationStateLocked();
    }
  }
  return ok;
}

bool BroSDK::InitializeAsync(const SDKInit &init, Result *result) {
  return InitializeAsync(init, nullptr, result);
}

bool BroSDK::InitializeAsync(const SDKInit &init, ResultHandler handler,
                             Result *result) {
  Result localResult;
  Result &out = result ? *result : localResult;

  if (!LoadSdkLibrary(init.sdkLibraryPath, &out)) {
    return false;
  }

  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (initialized_) {
      out.ok = true;
      out.code = 0;
      out.message = "brosdk is already initialized.";
      out.response = cachedInitResponseJson_;
      out.initResponse = cachedInitResponse_;
      return true;
    }
    if (initializing_) {
      out.ok = true;
      out.code = 0;
      out.message = "brosdk initialization is already in progress.";
      out.response.clear();
      out.initResponse = InitResponse{};
      return true;
    }
    initResultHandler_ = std::move(handler);
  }

  SDKInit resolvedInit = init;
  if (!ResolveInitUserSigForLoadedSdk(&resolvedInit, &out)) {
    std::lock_guard<std::mutex> lock(mutex_);
    ResetInitializationStateLocked();
    return false;
  }

  const std::string requestJson = BuildInitJson(resolvedInit);
  if (requestJson.empty()) {
    out.ok = false;
    out.code = -1;
    out.message = "failed to serialize SDK init request.";
    out.response.clear();
    out.initResponse = InitResponse{};
    std::lock_guard<std::mutex> lock(mutex_);
    ResetInitializationStateLocked();
    return false;
  }

  RegisterNativeLogCallback(nullptr);

  sdk_handle_t handle = nullptr;
  const int32_t initCppCode = fns_.init_cpp(&handle);
  if (!FillCodeResult(initCppCode, "brosdk C++ interface acquired.", &out)) {
    std::lock_guard<std::mutex> lock(mutex_);
    ResetInitializationStateLocked();
    return false;
  }

  auto *sdk = static_cast<ISDK *>(handle);
  if (!sdk) {
    out.ok = false;
    out.code = -1;
    out.message = "brosdk C++ interface is unavailable.";
    out.response.clear();
    out.initResponse = InitResponse{};
    std::lock_guard<std::mutex> lock(mutex_);
    ResetInitializationStateLocked();
    return false;
  }

  {
    std::lock_guard<std::mutex> lock(mutex_);
    sdk_ = sdk;
  }

  if (!RegisterNativeResultCallback(&out)) {
    std::lock_guard<std::mutex> lock(mutex_);
    ResetInitializationStateLocked();
    return false;
  }

  handle = nullptr;
  const int32_t code =
      fns_.init_async(&handle, requestJson.data(), requestJson.size());
  const bool ok =
      FillCodeResult(code, "brosdk initialization accepted.", &out);

  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (handle)
      sdk_ = ok ? static_cast<ISDK *>(handle) : nullptr;
    initialized_ = false;
    initializing_ = ok;
    if (!ok) {
      ResetInitializationStateLocked();
    }
  }

  return ok;
}

void BroSDK::ResetInitializationState() {
  std::lock_guard<std::mutex> lock(mutex_);
  ResetInitializationStateLocked();
}

void BroSDK::Shutdown() {
  ISDK *sdk = nullptr;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    sdk = sdk_;
    ResetInitializationStateLocked();
  }

  if (sdk) {
    try {
      (void)sdk->Shutdown();
    } catch (...) {
    }
  }
}

bool BroSDK::RegisterNativeResultCallback(Result *result) {
  ISDK *sdk = nullptr;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    sdk = sdk_;
  }
  if (!sdk) {
    if (result) {
      result->ok = false;
      result->code = -1;
      result->message = "brosdk C++ interface is unavailable.";
      result->response.clear();
    }
    return false;
  }

  return FillCodeResult(sdk->RegisterResultCb(&BroSDK::NativeResultCallback,
                                              this),
                        "result callback registered.", result);
}

bool BroSDK::RegisterNativeLogCallback(Result *result) {
  if (!fns_.register_log_cb) {
    if (result) {
      result->ok = false;
      result->code = -1;
      result->message = "brosdk library is not loaded.";
      result->response.clear();
    }
    return false;
  }
  const int32_t code = fns_.register_log_cb(&BroSDK::NativeLogCallback);
  return FillCodeResult(code, "log callback registered.", result);
}

void BroSDK::NativeResultCallback(int32_t code, void *userData,
                                  const char *data, std::size_t len) {
  auto *self = static_cast<BroSDK *>(userData);
  if (self) {
    self->OnNativeResult(code, data, len);
  }
}

void BroSDK::NativeLogCallback(sdk_log_type_t type, const char *data,
                               std::size_t len) {
  BroSDK::Get().OnNativeLog(type, data, len);
}

void BroSDK::OnNativeResult(int32_t code, const char *data, std::size_t len) {
  std::string payload;
  if (data && len > 0) {
    payload.assign(data, len);
  }

  const std::string type = ExtractTopLevelString(payload, "type");
  const bool initTerminalEvent = IsInitTerminalEvent(type);

  Result eventResult = BuildCallbackResult(code, data, len);
  Result initResult = eventResult;
  if (initTerminalEvent) {
    initResult.ok = initResult.ok && type == "sdk-init-success";
    if (!initResult.ok && initResult.message.empty()) {
      initResult.message = "brosdk initialization failed.";
    }
  }

  ResultHandler eventHandler;
  ResultHandler initHandler;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    eventHandler = resultEventHandler_;
    if (initTerminalEvent) {
      const bool initOk = initResult.ok && type == "sdk-init-success";
      initializing_ = false;
      initHandler = std::move(initResultHandler_);
      initResultHandler_ = nullptr;
      if (initOk) {
        initialized_ = true;
        CacheInitResponseLocked(initResult);
      } else {
        ResetInitializationStateLocked();
      }
    }
  }

  if (eventHandler) {
    eventHandler(eventResult);
  }
  if (initHandler) {
    initHandler(initResult);
  }
}

void BroSDK::OnNativeLog(sdk_log_type_t type, const char *data,
                         std::size_t len) {
  if (!data || len == 0) {
    return;
  }

  LogEvent event;
  event.type = type;
  event.data = FromUtf8(data, len);

  LogHandler handler;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    cachedLogEvents_.push_back(event);
    while (cachedLogEvents_.size() > kMaxCachedSdkLogEvents) {
      cachedLogEvents_.pop_front();
    }
    handler = logEventHandler_;
  }

  if (handler) {
    handler(event);
  }
}

bool BroSDK::UpdateToken(const std::string &request, Result *result) {
  return CallAsync(request, result, &ISDK::UpdateToken);
}

bool BroSDK::Info(Result *result) {
  if (!EnsureSdk(result)) {
    return false;
  }

  char *responseData = nullptr;
  std::size_t responseLen = 0;
  const int32_t code = sdk_->Info(&responseData, &responseLen);
  const bool ok = FillBufferResult(code, responseData, responseLen,
                                   "sdk info read.", result);
  if (responseData) {
    SDKFree(responseData);
  }
  if (ok && result) {
    String parseError;
    InitResponse refreshed = GetCachedInitResponse();
    if (ParseInitResponseJson(result->response, &refreshed, &parseError)) {
      std::lock_guard<std::mutex> lock(mutex_);
      cachedInitResponse_.brwLoadedCores =
          std::move(refreshed.brwLoadedCores);
    }
  }
  return ok;
}

bool BroSDK::BrowserInfo(Result *result) {
  if (!EnsureSdk(result)) {
    return false;
  }

  char *responseData = nullptr;
  std::size_t responseLen = 0;
  const int32_t code = sdk_->BrowserInfo(&responseData, &responseLen);
  const bool ok = FillBufferResult(code, responseData, responseLen,
                                   "browser info read.", result);
  if (responseData) {
    SDKFree(responseData);
  }
  return ok;
}

bool BroSDK::GetUserSig(const std::string &request, Result *result) {
  return CallSync(request, result, &ISDK::GetUserSig);
}

bool BroSDK::NetworkDiagnostics(const std::string &request, Result *result) {
  return CallSync(request, result, &ISDK::NetworkDiagnostics);
}

bool BroSDK::SystemProxyDiagnostics(Result *result) {
  if (!EnsureSdk(result)) {
    return false;
  }

  char *responseData = nullptr;
  std::size_t responseLen = 0;
  const int32_t code =
      sdk_->SystemProxyDiagnostics(&responseData, &responseLen);
  const bool ok = FillBufferResult(code, responseData, responseLen,
                                   "system proxy diagnostics read.", result);
  if (ok && result) {
    result->message = "system proxy diagnostics read.";
  }
  if (responseData) {
    SDKFree(responseData);
  }
  return ok;
}

bool BroSDK::BrowserInstall(const std::string &request, Result *result) {
  return CallAsync(request, result, &ISDK::BrowserInstall);
}

bool BroSDK::BrowserOpen(const std::string &request, Result *result) {
  return CallAsync(request, result, &ISDK::BrowserOpen);
}

bool BroSDK::BrowserClose(const std::string &request, Result *result) {
  return CallAsync(request, result, &ISDK::BrowserClose);
}

bool BroSDK::BrowserCleanup(const std::string &request, Result *result) {
  return CallSync(request, result, &ISDK::BrowserCleanup);
}

bool BroSDK::BrowserCommand(const std::string &request, Result *result) {
  return CallSync(request, result, &ISDK::BrowserCommand);
}

bool BroSDK::BrowserEnvCheck(const std::string &request, Result *result) {
  return CallSync(request, result, &ISDK::BrowserEnvCheck);
}

bool BroSDK::CreateEnv(const std::string &request, Result *result) {
  return CallSync(request, result, &ISDK::CreateEnv);
}

bool BroSDK::UpdateEnv(const std::string &request, Result *result) {
  return CallSync(request, result, &ISDK::UpdateEnv);
}

bool BroSDK::PageEnv(const std::string &request, Result *result) {
  return CallSync(request, result, &ISDK::PageEnv);
}

bool BroSDK::GetEnvInfo(const std::string &request, Result *result) {
  return CallSync(request, result, &ISDK::GetEnvInfo);
}

bool BroSDK::DestroyEnv(const std::string &request, Result *result) {
  return CallSync(request, result, &ISDK::DestroyEnv);
}

bool BroSDK::GetCookieHistory(const std::string &request, Result *result) {
  return CallSync(request, result, &ISDK::GetCookieHistory);
}

bool BroSDK::GetCookiesLocal(const std::string &request, Result *result) {
  return CallSync(request, result, &ISDK::GetCookiesLocal);
}

bool BroSDK::SetCookiesLocal(const std::string &request, Result *result) {
  return CallSync(request, result, &ISDK::SetCookiesLocal);
}

bool BroSDK::GetCookiesRemote(const std::string &request, Result *result) {
  return CallSync(request, result, &ISDK::GetCookiesRemote);
}

bool BroSDK::SetCookiesRemote(const std::string &request, Result *result) {
  return CallSync(request, result, &ISDK::SetCookiesRemote);
}

bool BroSDK::CheckCookiesHealth(const std::string &request, Result *result) {
  if (!EnsureSdk(result)) {
    return false;
  }
  if (!fns_.cookies_health_check) {
    if (result) {
      result->ok = false;
      result->code = -1;
      result->message =
          "loaded brosdk does not support sdk_cookies_health_check.";
      result->response.clear();
      result->initResponse = InitResponse{};
    }
    return false;
  }

  char *responseData = nullptr;
  std::size_t responseLen = 0;
  const int32_t code = fns_.cookies_health_check(
      request.data(), request.size(), &responseData, &responseLen);
  const bool ok = FillBufferResult(code, responseData, responseLen,
                                   "cookie health check succeeded.", result);
  if (responseData) {
    SDKFree(responseData);
  }
  return ok;
}

bool BroSDK::RegisterResultCallback(sdk_result_cb_t cb, void *userData,
                                    Result *result) {
  if (!EnsureSdk(result)) {
    return false;
  }
  return FillCodeResult(sdk_->RegisterResultCb(cb, userData),
                        "result callback registered.", result);
}

bool BroSDK::RegisterLogCallback(sdk_log_cb_t cb, Result *result) {
  if (!fns_.register_log_cb) {
    if (result) {
      result->ok = false;
      result->code = -1;
      result->message = "brosdk library is not loaded.";
      result->response.clear();
    }
    return false;
  }
  return FillCodeResult(fns_.register_log_cb(cb),
                        "log callback registered.", result);
}

bool BroSDK::RegisterCookiesStorageCallback(sdk_cookies_storage_cb_t cb,
                                            void *userData, Result *result) {
  if (!EnsureSdk(result)) {
    return false;
  }
  return FillCodeResult(sdk_->RegisterCookiesStorageCb(cb, userData),
                        "cookies storage callback registered.", result);
}

void BroSDK::SetResultEventHandler(ResultHandler handler) {
  std::lock_guard<std::mutex> lock(mutex_);
  resultEventHandler_ = std::move(handler);
}

void BroSDK::SetLogEventHandler(LogHandler handler) {
  std::vector<LogEvent> cachedEvents;
  LogHandler activeHandler;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    logEventHandler_ = std::move(handler);
    activeHandler = logEventHandler_;
    if (activeHandler) {
      cachedEvents.assign(cachedLogEvents_.begin(), cachedLogEvents_.end());
    }
  }

  if (!activeHandler) {
    return;
  }

  if (fns_.register_log_cb) {
    fns_.register_log_cb(&BroSDK::NativeLogCallback);
  }

  for (const auto &event : cachedEvents) {
    activeHandler(event);
  }
}

std::string BroSDK::BuildInitJson(const SDKInit &init) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  if (!init.apiKey.empty()) {
    AddStringMember(doc, "apiKey", ToUtf8String(init.apiKey), allocator);
  }
  if (!init.userSig.empty()) {
    AddStringMember(doc, "userSig", ToUtf8String(init.userSig), allocator);
  }
  if (!init.workDir.empty()) {
    AddStringMember(doc, "workDir", PathToUtf8String(init.workDir), allocator);
  }
  if (!init.extsDir.empty()) {
    AddStringMember(doc, "extsDir", PathToUtf8String(init.extsDir), allocator);
  }
  if (!init.logoPath.empty()) {
    AddStringMember(doc, "logoPath", PathToUtf8String(init.logoPath),
                    allocator);
  }
  if (init.autoUpdateKernel != -1) {
    doc.AddMember("autoUpdateKernel", init.autoUpdateKernel != 0, allocator);
  }
  doc.AddMember("port", init.port, allocator);
  doc.AddMember("debug", init.debug, allocator);
  doc.AddMember("verbose", init.verbose, allocator);
  if (!init.sdkApiUrl.empty()) {
    AddStringMember(doc, "sdkApiUrl", ToUtf8String(init.sdkApiUrl), allocator);
  }
  return JsonToString(doc);
}

bool BroSDK::ParseInitResponseJson(const String &json,
                                   InitResponse *response,
                                   String *errorMessage) {
  if (!response) {
    if (errorMessage) {
      *errorMessage = "SDK init response output is null.";
    }
    return false;
  }

  *response = InitResponse{};
  const std::string utf8 = json.Utf8();
  if (utf8.empty()) {
    if (errorMessage) {
      *errorMessage = "SDK init response is empty.";
    }
    return false;
  }

  rapidjson::Document doc;
  if (doc.Parse(utf8.data(), utf8.size()).HasParseError() || !doc.IsObject()) {
    const std::string normalized = NormalizeInitResponseJson(utf8);
    if (normalized.empty() ||
        doc.Parse(normalized.data(), normalized.size()).HasParseError() ||
        !doc.IsObject()) {
      if (errorMessage) {
        *errorMessage = "failed to parse SDK init response JSON.";
      }
      return false;
    }
  }
  response->rawJson = StringFromUtf8(std::string_view(utf8.data(), utf8.size()));

  auto parseWorkDirAndAppId = [&](const rapidjson::Value &object) {
    if (!object.IsObject()) {
      return;
    }
    if (response->workDir.empty()) {
      const auto workDir = object.FindMember("workDir");
      if (workDir != object.MemberEnd() && workDir->value.IsString()) {
        response->workDir = Config::StringToPath(StringFromUtf8(std::string_view(
            workDir->value.GetString(), workDir->value.GetStringLength())));
      }
    }
    if (response->appId.empty()) {
      const auto appId = object.FindMember("appId");
      if (appId != object.MemberEnd()) {
        if (appId->value.IsString()) {
          response->appId.assign(appId->value.GetString(),
                                 appId->value.GetStringLength());
        } else if (appId->value.IsUint64()) {
          response->appId = std::to_string(appId->value.GetUint64());
        } else if (appId->value.IsUint()) {
          response->appId = std::to_string(appId->value.GetUint());
        } else if (appId->value.IsInt64() && appId->value.GetInt64() > 0) {
          response->appId = std::to_string(appId->value.GetInt64());
        } else if (appId->value.IsInt() && appId->value.GetInt() > 0) {
          response->appId = std::to_string(appId->value.GetInt());
        }
      }
    }
  };

  parseWorkDirAndAppId(doc);

  const auto code = doc.FindMember("code");
  if (code != doc.MemberEnd()) {
    if (code->value.IsInt()) {
      response->code = code->value.GetInt();
    } else if (code->value.IsUint()) {
      response->code = static_cast<int32_t>(code->value.GetUint());
    }
  }

  const auto type = doc.FindMember("type");
  if (type != doc.MemberEnd() && type->value.IsString()) {
    response->type = StringFromUtf8(std::string_view(
        type->value.GetString(), type->value.GetStringLength()));
  }

  const auto msg = doc.FindMember("msg");
  if (msg != doc.MemberEnd() && msg->value.IsString()) {
    response->message = StringFromUtf8(std::string_view(
        msg->value.GetString(), msg->value.GetStringLength()));
  }
  if (response->message.empty()) {
    for (const char *name : {"message", "errorMessage", "error", "reason"}) {
      const auto value = doc.FindMember(name);
      if (value != doc.MemberEnd() && value->value.IsString()) {
        response->message = StringFromUtf8(std::string_view(
            value->value.GetString(), value->value.GetStringLength()));
        break;
      }
    }
  }

  bool hasSupportedCoreList = false;
  auto parseLoadedCores = [&](const rapidjson::Value &array,
                              bool augmentSupported) {
    if (!array.IsArray()) {
      return;
    }
    for (const auto &item : array.GetArray()) {
      if (!item.IsObject()) {
        continue;
      }
      int major = 0;
      const auto majorMember = item.FindMember("major");
      if (majorMember == item.MemberEnd() ||
          !ReadJsonInt(majorMember->value, &major)) {
        const auto majorVersion = item.FindMember("majorVersion");
        if (majorVersion == item.MemberEnd() ||
            !ReadJsonInt(majorVersion->value, &major)) {
          const auto version = item.FindMember("version");
          if (version == item.MemberEnd() ||
              !ReadJsonInt(version->value, &major)) {
            continue;
          }
        }
      }
      std::string coreType = ReadJsonString(item, "type");
      if (coreType.empty()) {
        coreType = ReadJsonString(item, "kernelId");
      }
      if (coreType.empty()) {
        coreType = ReadJsonString(item, "core");
      }
      if (coreType.empty()) {
        coreType = ReadJsonString(item, "name");
      }
      std::string md5 = ReadJsonString(item, "md5");
      AddInstalledBrowserCore(response, coreType, major, std::move(md5));
      if (augmentSupported && !hasSupportedCoreList) {
        AddSupportedBrowserCore(response, coreType, major);
      }
    }
  };

  const auto data = doc.FindMember("data");
  if (data != doc.MemberEnd() && data->value.IsObject()) {
    parseWorkDirAndAppId(data->value);

    const std::string dataJson = JsonToString(data->value);
    response->dataJson =
        StringFromUtf8(std::string_view(dataJson.data(), dataJson.size()));

    const auto port = data->value.FindMember("port");
    int parsedPort = 0;
    if (port != data->value.MemberEnd() &&
        ReadJsonInt(port->value, &parsedPort)) {
      if (parsedPort >= 0 && parsedPort <= 65535) {
        response->hasPort = true;
        response->port = static_cast<uint16_t>(parsedPort);
      }
    }

    const auto supportedMajors = data->value.FindMember("brwSupportedMajors");
    if (supportedMajors != data->value.MemberEnd() &&
        supportedMajors->value.IsArray()) {
      for (const auto &item : supportedMajors->value.GetArray()) {
        int major = 0;
        std::string coreType = "chrome";
        std::string md5;
        bool parsed = ReadJsonInt(item, &major);
        if (!parsed && item.IsObject()) {
          const auto majorMember = item.FindMember("major");
          parsed = majorMember != item.MemberEnd() &&
                   ReadJsonInt(majorMember->value, &major);
          const std::string explicitType = ReadJsonString(item, "type");
          const std::string kernelId = ReadJsonString(item, "kernelId");
          if (!explicitType.empty()) {
            coreType = explicitType;
          } else if (!kernelId.empty()) {
            coreType = kernelId;
          }
          md5 = ReadJsonString(item, "md5");
        }
        if (parsed) {
          AddSupportedBrowserCore(response, std::move(coreType), major,
                                  std::move(md5));
          hasSupportedCoreList = true;
        }
      }
    }

    const auto brwLoaded = data->value.FindMember("brwLoaded");
    if (brwLoaded != data->value.MemberEnd())
      parseLoadedCores(brwLoaded->value, true);

    const auto info = data->value.FindMember("info");
    if (info != data->value.MemberEnd() && info->value.IsObject()) {
      const auto coresInfo = info->value.FindMember("coresInfo");
      if (coresInfo != info->value.MemberEnd())
        parseLoadedCores(coresInfo->value, false);
    }
  }

  const auto coresInfo = doc.FindMember("coresInfo");
  if (coresInfo != doc.MemberEnd())
    parseLoadedCores(coresInfo->value, false);

  if (response->type.empty()) {
    const std::string topLevelType = ExtractTopLevelString(utf8, "type");
    response->type = StringFromUtf8(topLevelType);
  }
  if (response->message.empty()) {
    const std::string topLevelMsg = ExtractTopLevelString(utf8, "msg");
    response->message = StringFromUtf8(topLevelMsg);
  }

  if (!IsInitSuccessType(response->type.Utf8()) &&
      response->type.Utf8() != "sdk-init-failed" &&
      response->type.Utf8() != "sdk-info-success") {
    if (errorMessage) {
      *errorMessage = "SDK init response is not an init terminal event.";
    }
    return false;
  }
  return true;
}

bool BroSDK::FillCodeResult(int32_t code, const String &successMessage,
                            Result *result) const {
  const bool ok = IsSuccessCode(code);
  if (result) {
    result->ok = ok;
    result->code = code;
    result->response.clear();
    result->initResponse = InitResponse{};
    result->message = ok ? successMessage : FormatSdkCode(code);
  }
  return ok;
}

bool BroSDK::FillBufferResult(int32_t code, char *responseData,
                              std::size_t responseLen,
                              const String &successMessage,
                              Result *result) const {
  const bool ok = IsOkCode(code);
  if (result) {
    result->ok = ok;
    result->code = code;
    result->response = FromUtf8(responseData, responseLen);
    result->initResponse = InitResponse{};
    result->message =
        ok ? (result->response.empty() ? successMessage : result->response)
           : FormatSdkCode(code);
    if (!ok && !result->response.empty()) {
      result->message += "\n";
      result->message += result->response;
    }
  }
  return ok;
}

bool BroSDK::CallAsync(const std::string &request, Result *result,
                       int32_t (ISDK::*method)(const char *, std::size_t)
                           const) {
  if (!EnsureSdk(result)) {
    return false;
  }
  const int32_t code = (sdk_->*method)(request.data(), request.size());
  return FillCodeResult(code, "brosdk request accepted.", result);
}

bool BroSDK::CallSync(const std::string &request, Result *result,
                      int32_t (ISDK::*method)(const char *, std::size_t,
                                              char **, std::size_t *) const) {
  if (!EnsureSdk(result)) {
    return false;
  }

  char *responseData = nullptr;
  std::size_t responseLen = 0;
  const int32_t code = (sdk_->*method)(request.data(), request.size(),
                                       &responseData, &responseLen);
  const bool ok = FillBufferResult(code, responseData, responseLen,
                                   "brosdk request succeeded.", result);
  if (responseData) {
    SDKFree(responseData);
  }
  return ok;
}

void BroSDK::CacheInitResponseLocked(const Result &result) {
  cachedInitResponse_ = result.initResponse;
  cachedInitResponseJson_ = result.response;
}

void BroSDK::ClearCachedInitResponseLocked() {
  cachedInitResponse_ = InitResponse{};
  cachedInitResponseJson_.clear();
}

void BroSDK::ResetInitializationStateLocked() {
  sdk_ = nullptr;
  initialized_ = false;
  initializing_ = false;
  initResultHandler_ = nullptr;
  ClearCachedInitResponseLocked();
}

} // namespace brostu
