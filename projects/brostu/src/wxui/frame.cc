#include "brostu.h"
#include "brosdk_err_map.hpp"
#include "storage.h"

#include <dispatch/path.hpp>
#include <httplib.h>
#include <libcrypt/include/libcrypt.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cerrno>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <initializer_list>
#include <limits>
#include <memory>
#include <mutex>
#include <sstream>
#include <string_view>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <wx/clipbrd.h>
#include <wx/colour.h>
#include <wx/dataobj.h>
#include <wx/dcbuffer.h>
#include <wx/dcclient.h>
#include <wx/datetime.h>
#include <wx/filedlg.h>
#include <wx/menu.h>
#include <wx/panel.h>
#include <wx/stattext.h>
#include <wx/utils.h>
#include <wx/window.h>

namespace brostu {
namespace {

constexpr int kEnvironmentListPageSize = 20;
constexpr int kEnvironmentCacheSyncPageSize = 100;
constexpr int kEnvironmentCacheSyncMaxPages = 1000;
constexpr std::size_t kMaxSharedLogRows = 2048;
constexpr std::size_t kMaxRawJsonBytes = 256 * 1024;
constexpr std::size_t kMaxEnvIdBytes = 128;
constexpr std::size_t kMaxUrlBytes = 2048;
constexpr std::size_t kMaxProxyUrlBytes = 2048;
constexpr std::size_t kMaxTokenBytes = 32 * 1024;
constexpr const char *kDefaultBrowserOpenUrl = "https://myip.ipipv.com";
constexpr const char *kLegacyDefaultBrowserOpenUrl =
    "https://www.baidu.com/s?ie=UTF-8&wd=";
constexpr std::size_t kEnvironmentListColumnEnvId = 0;
constexpr std::size_t kEnvironmentListColumnName = 1;
constexpr std::size_t kEnvironmentListColumnKernel = 2;
constexpr std::size_t kEnvironmentListColumnKernelVersion = 3;
constexpr std::size_t kEnvironmentListColumnCustomerId = 7;
constexpr std::size_t kEnvironmentListColumnSerial = 8;
constexpr std::size_t kEnvironmentListDataColumns = 9;
constexpr std::size_t kEnvironmentListBatchOpenColumns = 2;
constexpr std::size_t kEnvironmentListActionColumns = 1;
constexpr std::size_t kEnvironmentListVisibleColumns =
    kEnvironmentListDataColumns + kEnvironmentListBatchOpenColumns +
    kEnvironmentListActionColumns;
constexpr bool kEnvironmentListBatchOpenEnabled = false;
constexpr bool kEnvironmentListCleanBeforeOpenEnabled = true;
constexpr std::size_t kEnvironmentListHiddenStatusColumn = 9;
constexpr std::size_t kEnvironmentListHiddenUpdatedAtColumn = 10;
constexpr int kEnvironmentListRowHeight = 32;
constexpr int kBrowserStatusUnknown = 0;
constexpr int kBrowserStatusStarting = 1;
constexpr int kBrowserStatusStarted = 2;
constexpr int kBrowserStatusStopping = 3;
constexpr int kBrowserStatusStopped = 4;
constexpr int kBrowserStatusStartFailed = 6;
constexpr int kBrowserStatusStopFailed = 7;
constexpr int kBrowserStatusDownloading = 8;
constexpr int kBrowserStatusPreparing = 9;
constexpr const char *kDefaultRefreshUserSig =
    "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9."
    "eyJyaWQiOiIyMDM0MTY5MjIyODQ1Njk4MDQ4IiwiYWlkIjoyMDIxNDA0MjkxOTY0Nj"
    "A0NDE2LCJ1aWQiOjIwMjE0MDI0ODk2NDcwMDk3OTIsImNpZCI6ImJmOGViMjk2ZjFj"
    "NWJhNzM3MzZhYTdlYmRjNDg3ZGJkIiwiaXNzIjoiYnMiLCJleHAiOjE3NzM5MDUxNT"
    "B9.tpYCvcYgHqs7ODIAPXXVeXj0k3J-gvhRE_SAABDLfHA";

constexpr bool kUseNativeFrameStatusBar = true;

constexpr bool kUseNativeMenuBar = true;
constexpr const char *kMcpProtocolVersion = "2025-06-18";
constexpr std::size_t kMcpMaxArgumentsBytes = 256 * 1024;
constexpr int kMcpDefaultHttpTimeoutSeconds = 45;
constexpr const char *kDefaultMcpScriptFileName =
    "brosdk-agent-demo.py";
constexpr const char *kDefaultMcpScriptArgs =
    "--baidu-demo --baidu-random-count 5 --baidu-report -";

std::string L(Localization::TextId id) {
  return Localization::TextUtf8(id);
}

const char *LocalizedCopy(const char *zhCN, const char *zhTW,
                          const char *enUS) {
  switch (Localization::CurrentLanguage()) {
  case Localization::Language::ZhCN:
    return zhCN;
  case Localization::Language::ZhTW:
    return zhTW;
  case Localization::Language::EnUS:
    return enUS;
  }
  return zhCN;
}

std::string TrimUtf8(std::string value) {
  const auto begin = value.find_first_not_of(" \t\r\n");
  if (begin == std::string::npos) {
    return {};
  }
  const auto end = value.find_last_not_of(" \t\r\n");
  return value.substr(begin, end - begin + 1);
}

void ReplaceAll(std::string &value, std::string_view from,
                std::string_view to) {
  if (from.empty())
    return;
  std::size_t pos = 0;
  while ((pos = value.find(from, pos)) != std::string::npos) {
    value.replace(pos, from.size(), to);
    pos += to.size();
  }
}

std::string NormalizeJsonEditorSyntax(std::string value) {
  ReplaceAll(value, "\xE2\x80\x9C", "\""); // left double quotation mark
  ReplaceAll(value, "\xE2\x80\x9D", "\""); // right double quotation mark
  ReplaceAll(value, "\xE2\x80\x9E", "\""); // double low-9 quotation mark
  ReplaceAll(value, "\xE2\x80\x9F", "\""); // double high-reversed-9 mark
  ReplaceAll(value, "\xEF\xBC\x82", "\""); // fullwidth quotation mark
  ReplaceAll(value, "\xE2\x80\x98", "'");  // left single quotation mark
  ReplaceAll(value, "\xE2\x80\x99", "'");  // right single quotation mark
  ReplaceAll(value, "\xE2\x80\x9A", "'");  // single low-9 quotation mark
  ReplaceAll(value, "\xE2\x80\x9B", "'");  // single high-reversed-9 mark
  return value;
}

std::string NormalizeCommandArgText(std::string value) {
  ReplaceAll(value, "\xE2\x80\x94", "--"); // em dash from smart "--"
  ReplaceAll(value, "\xE2\x80\x90", "-");  // hyphen
  ReplaceAll(value, "\xE2\x80\x91", "-");  // non-breaking hyphen
  ReplaceAll(value, "\xE2\x80\x92", "-");  // figure dash
  ReplaceAll(value, "\xE2\x80\x93", "-");  // en dash
  ReplaceAll(value, "\xE2\x88\x92", "-");  // minus sign
  ReplaceAll(value, "\xEF\xBC\x8D", "-");  // fullwidth hyphen-minus
  return value;
}

bool ParseJsonDocument(std::string_view json, rapidjson::Document &doc,
                       std::string *normalizedJson = nullptr) {
  std::string raw = TrimUtf8(std::string(json));
  if (raw.empty())
    return false;

  if (!doc.Parse(raw.data(), raw.size()).HasParseError()) {
    if (normalizedJson)
      *normalizedJson = std::move(raw);
    return true;
  }

  std::string normalized = NormalizeJsonEditorSyntax(std::move(raw));
  if (!doc.Parse(normalized.data(), normalized.size()).HasParseError()) {
    if (normalizedJson)
      *normalizedJson = std::move(normalized);
    return true;
  }
  return false;
}

void NormalizeJsonArrayStrings(rapidjson::Value &value,
                               rapidjson::Document::AllocatorType &allocator,
                               std::string (*normalize)(std::string)) {
  if (!value.IsArray() || !normalize)
    return;
  for (auto &item : value.GetArray()) {
    if (!item.IsString())
      continue;
    std::string text{item.GetString(), item.GetStringLength()};
    text = normalize(std::move(text));
    item.SetString(text.c_str(), static_cast<rapidjson::SizeType>(text.size()),
                   allocator);
  }
}

std::string JsonToString(const rapidjson::Value &value, bool pretty = false) {
  rapidjson::StringBuffer buffer;
  if (pretty) {
    rapidjson::PrettyWriter<rapidjson::StringBuffer> writer(buffer);
    value.Accept(writer);
  } else {
    rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
    value.Accept(writer);
  }
  return std::string(buffer.GetString(), buffer.GetSize());
}

std::string PrettyJsonOrRaw(const std::string &json) {
  rapidjson::Document doc;
  if (!ParseJsonDocument(json, doc)) {
    return json;
  }
  return JsonToString(doc, true);
}

bool ExtractResponseDataJson(const std::string &response, std::string *dataJson,
                             std::string *errorMessage) {
  if (dataJson)
    dataJson->clear();
  rapidjson::Document doc;
  if (!ParseJsonDocument(response, doc)) {
    if (errorMessage)
      *errorMessage = "GetEnvInfo 返回不是有效 JSON。";
    return false;
  }
  if (!doc.IsObject()) {
    if (errorMessage)
      *errorMessage = "GetEnvInfo 返回 JSON 顶层不是对象。";
    return false;
  }
  const auto it = doc.FindMember("data");
  if (it == doc.MemberEnd()) {
    if (errorMessage)
      *errorMessage = "GetEnvInfo 返回体缺少 data 字段。";
    return false;
  }
  if (dataJson)
    *dataJson = JsonToString(it->value, true);
  return true;
}

std::string ExtractJsonStringField(const std::string &json, const char *name) {
  rapidjson::Document doc;
  if (!name || !*name || !ParseJsonDocument(json, doc) || !doc.IsObject()) {
    return {};
  }
  const auto it = doc.FindMember(name);
  if (it == doc.MemberEnd() || !it->value.IsString()) {
    return {};
  }
  return std::string(it->value.GetString(), it->value.GetStringLength());
}

std::string JsonScalarToDisplayString(const rapidjson::Value &value) {
  if (value.IsString()) {
    return {value.GetString(), value.GetStringLength()};
  }
  if (value.IsBool()) {
    return value.GetBool() ? "true" : "false";
  }
  if (value.IsUint64())
    return std::to_string(value.GetUint64());
  if (value.IsInt64())
    return std::to_string(value.GetInt64());
  if (value.IsUint())
    return std::to_string(value.GetUint());
  if (value.IsInt())
    return std::to_string(value.GetInt());
  if (value.IsDouble())
    return std::to_string(value.GetDouble());
  return {};
}

std::string FindTopLevelDisplayField(const rapidjson::Value &object,
                                     std::initializer_list<const char *> names) {
  if (!object.IsObject())
    return {};
  for (const char *name : names) {
    const auto it = object.FindMember(name);
    if (it != object.MemberEnd()) {
      return JsonScalarToDisplayString(it->value);
    }
  }
  return {};
}

std::string JsonScalarToString(const rapidjson::Value &value) {
  if (value.IsString()) {
    return {value.GetString(), value.GetStringLength()};
  }
  if (value.IsUint64())
    return std::to_string(value.GetUint64());
  if (value.IsInt64())
    return std::to_string(value.GetInt64());
  if (value.IsUint())
    return std::to_string(value.GetUint());
  if (value.IsInt())
    return std::to_string(value.GetInt());
  return {};
}

std::string ExtractEnvIdFromValue(const rapidjson::Value &value,
                                  int depth = 0) {
  if (depth > 4 || !value.IsObject()) {
    return {};
  }

  for (const char *name : {"envId", "envID", "environmentId", "id"}) {
    const auto it = value.FindMember(name);
    if (it != value.MemberEnd()) {
      const std::string envId = JsonScalarToString(it->value);
      if (!envId.empty())
        return envId;
    }
  }

  for (const char *name : {"envs", "envIds", "envIDList"}) {
    const auto it = value.FindMember(name);
    if (it == value.MemberEnd() || !it->value.IsArray() || it->value.Empty()) {
      continue;
    }
    const auto &first = it->value[0];
    if (first.IsObject()) {
      const std::string envId = ExtractEnvIdFromValue(first, depth + 1);
      if (!envId.empty())
        return envId;
    }
    const std::string envId = JsonScalarToString(first);
    if (!envId.empty())
      return envId;
  }

  for (const char *name : {"data", "payload", "result"}) {
    const auto it = value.FindMember(name);
    if (it != value.MemberEnd() && it->value.IsObject()) {
      const std::string envId = ExtractEnvIdFromValue(it->value, depth + 1);
      if (!envId.empty())
        return envId;
    }
  }

  return {};
}

std::string ExtractEnvIdFromJson(const std::string &json) {
  rapidjson::Document doc;
  if (!ParseJsonDocument(json, doc)) {
    return {};
  }
  return ExtractEnvIdFromValue(doc);
}

std::vector<std::string> ExtractEnvIdsFromJson(const std::string &json) {
  rapidjson::Document doc;
  if (!ParseJsonDocument(json, doc) || !doc.IsObject()) {
    return {};
  }

  std::vector<std::string> envIds;
  auto append = [&envIds](std::string envId) {
    envId = TrimUtf8(std::move(envId));
    if (!envId.empty() &&
        std::find(envIds.begin(), envIds.end(), envId) == envIds.end()) {
      envIds.push_back(std::move(envId));
    }
  };

  append(ExtractEnvIdFromValue(doc));

  for (const char *name : {"envIds", "envs", "envIDList"}) {
    const auto it = doc.FindMember(name);
    if (it == doc.MemberEnd() || !it->value.IsArray()) {
      continue;
    }
    for (const auto &item : it->value.GetArray()) {
      if (item.IsObject()) {
        append(ExtractEnvIdFromValue(item));
      } else {
        append(JsonScalarToString(item));
      }
    }
  }

  return envIds;
}

int JsonLogLevelToInt(JsonLogLevel level) {
  switch (level) {
  case JsonLogLevel::Info:
    return 0;
  case JsonLogLevel::Success:
    return 1;
  case JsonLogLevel::Warn:
    return 2;
  case JsonLogLevel::Error:
    return 3;
  }
  return 0;
}

void PersistRuntimeRequest(const std::string &source, const std::string &action,
                           const std::string &title,
                           const std::string &request) {
  AppDatabase::RuntimeEvent event;
  event.source = source;
  event.action = action;
  event.title = title;
  event.envId = ExtractEnvIdFromJson(request);
  event.requestJson = request;
  event.message = "request";
  AppDatabase::Get().AppendRuntimeEvent(event);
}

void PersistRuntimeResult(const std::string &source, const std::string &action,
                          const std::string &title, const std::string &request,
                          const BroSDK::Result &result) {
  AppDatabase::RuntimeEvent event;
  event.source = source;
  event.action = action;
  event.title = title;
  event.envId = ExtractEnvIdFromJson(request);
  event.requestJson = request;
  event.responseJson = result.response.Utf8();
  event.message = result.message.Utf8();
  event.rawJson = event.responseJson;
  event.hasOk = true;
  event.ok = result.ok;
  event.hasCode = true;
  event.code = result.code;
  AppDatabase::Get().AppendRuntimeEvent(event);
}

std::string LoadEnvironmentUpdateRequestJson(const std::string &envId) {
  if (envId.empty()) {
    return {};
  }
  std::string errorMessage;
  const auto cached =
      AppDatabase::Get().GetEnvironmentUpdateRequest(envId, &errorMessage);
  if (!cached || TrimUtf8(*cached).empty()) {
    return {};
  }
  rapidjson::Document doc;
  if (!ParseJsonDocument(*cached, doc) || !doc.IsObject()) {
    return {};
  }
  return JsonToString(doc, true);
}

bool LoadEnvironmentRemark(const std::string &envId, std::string *remark) {
  if (envId.empty()) {
    return false;
  }
  std::string errorMessage;
  const auto cached =
      AppDatabase::Get().GetEnvironmentRemark(envId, &errorMessage);
  if (!cached) {
    return false;
  }
  if (remark) {
    *remark = *cached;
  }
  return true;
}

bool ExtractEnvironmentRemarkFromJson(const std::string &json,
                                      std::string *remark) {
  rapidjson::Document doc;
  if (!ParseJsonDocument(json, doc) || !doc.IsObject()) {
    return false;
  }
  if (const auto it = doc.FindMember("remark"); it != doc.MemberEnd()) {
    if (remark) {
      *remark = JsonScalarToString(it->value);
    }
    return true;
  }
  if (const auto it = doc.FindMember("remarks"); it != doc.MemberEnd()) {
    if (remark) {
      *remark = JsonScalarToString(it->value);
    }
    return true;
  }
  return false;
}

void PersistSuccessfulEnvironmentUpdateRequest(const std::string &request) {
  const std::string envId = ExtractEnvIdFromJson(request);
  if (envId.empty()) {
    return;
  }
  AppDatabase::Get().SaveEnvironmentUpdateRequest(envId,
                                                  PrettyJsonOrRaw(request));
  std::string remark;
  if (ExtractEnvironmentRemarkFromJson(request, &remark)) {
    AppDatabase::Get().SaveEnvironmentRemark(envId, remark);
  }
}

bool ExtractCookiesCallbackPayload(const std::string &payload,
                                   std::string *envId, std::string *cookiesJson,
                                   std::string *prettyPayload) {
  if (envId)
    envId->clear();
  if (cookiesJson)
    cookiesJson->clear();
  if (prettyPayload)
    prettyPayload->clear();

  rapidjson::Document doc;
  if (!ParseJsonDocument(payload, doc)) {
    return false;
  }

  if (prettyPayload) {
    *prettyPayload = JsonToString(doc, true);
  }
  if (envId) {
    *envId = ExtractEnvIdFromValue(doc);
  }

  const rapidjson::Value *cookies = nullptr;
  if (doc.IsArray()) {
    cookies = &doc;
  } else if (doc.IsObject()) {
    const auto direct = doc.FindMember("cookies");
    if (direct != doc.MemberEnd() && direct->value.IsArray()) {
      cookies = &direct->value;
    } else {
      const auto data = doc.FindMember("data");
      if (data != doc.MemberEnd() && data->value.IsObject()) {
        const auto nested = data->value.FindMember("cookies");
        if (nested != data->value.MemberEnd() && nested->value.IsArray()) {
          cookies = &nested->value;
        }
      }
    }
  }

  if (!cookies || !cookies->IsArray()) {
    return false;
  }
  if (cookiesJson) {
    *cookiesJson = JsonToString(*cookies, true);
  }
  return true;
}

std::size_t CountJsonArrayItems(const std::string &json) {
  rapidjson::Document doc;
  if (!ParseJsonDocument(json, doc) || !doc.IsArray()) {
    return 0;
  }
  return doc.Size();
}

void PersistCookiesStorageCallbackPayload(std::string payload) {
  std::string envId;
  std::string cookiesJson;
  std::string prettyPayload;
  const bool parsed = ExtractCookiesCallbackPayload(
      payload, &envId, &cookiesJson, &prettyPayload);

  AppDatabase::RuntimeEvent event;
  event.source = "sdk-cookies-storage";
  event.action = "cookies-storage-callback";
  event.title = "Browser / CookiesStorageCallback";
  event.envId = envId;
  event.responseJson = cookiesJson;
  event.rawJson = prettyPayload.empty() ? payload : prettyPayload;
  event.hasOk = true;
  event.ok = parsed && !envId.empty();
  event.message = event.ok ? "cookies callback received"
                           : "cookies callback payload parse failed";
  AppDatabase::Get().AppendRuntimeEvent(event);

  if (!event.ok) {
    return;
  }

  AppDatabase::Get().SaveEnvironmentCookies(envId, cookiesJson);
  AppDatabase::Get().AppendLog(
      "SDK Cookies",
      Format("== CookiesStorageCallback ==\nenvId: {}\ncookies: {} items\n",
             StringFromUtf8(envId),
             static_cast<int>(CountJsonArrayItems(cookiesJson)))
          .Utf8(),
      event.rawJson, JsonLogLevelToInt(JsonLogLevel::Info));
}

void SDK_CALL NativeCookiesStorageCallback(const char *data, std::size_t len,
                                           char **newData, std::size_t *newLen,
                                           void *userData) {
  (void)userData;
  if (newData)
    *newData = nullptr;
  if (newLen)
    *newLen = 0;
  std::string payload;
  if (data && len > 0) {
    payload.assign(data, len);
  }
  std::thread([payload = std::move(payload)]() mutable {
    PersistCookiesStorageCallbackPayload(std::move(payload));
  }).detach();
}

bool ValidateJsonPayload(const std::string &json, std::string *errorMessage) {
  const std::string raw = TrimUtf8(json);
  if (raw.empty()) {
    if (errorMessage)
      *errorMessage = "请求 JSON 不能为空。";
    return false;
  }
  if (raw.size() > kMaxRawJsonBytes) {
    if (errorMessage)
      *errorMessage = "请求 JSON 过大，请控制在 256KB 以内。";
    return false;
  }

  rapidjson::Document doc;
  if (!ParseJsonDocument(raw, doc)) {
    if (errorMessage)
      *errorMessage = "请求 JSON 解析失败，请检查格式。";
    return false;
  }
  if (!doc.IsObject()) {
    if (errorMessage)
      *errorMessage = "请求 JSON 顶层必须是对象。";
    return false;
  }
  return true;
}

bool IsSafeEnvId(const std::string &envId) {
  if (envId.empty() || envId.size() > kMaxEnvIdBytes) {
    return false;
  }
  return std::all_of(envId.begin(), envId.end(), [](unsigned char ch) {
    return std::isalnum(ch) || ch == '-' || ch == '_' || ch == ':' || ch == '.';
  });
}

bool IsValidCdpMethodName(const std::string &method) {
  if (method.empty() || method.size() > 128) {
    return false;
  }
  bool hasDot = false;
  for (unsigned char ch : method) {
    if (ch == '.') {
      hasDot = true;
      continue;
    }
    if (!std::isalnum(ch) && ch != '_' && ch != '-') {
      return false;
    }
  }
  return hasDot;
}

bool ShouldReloadAfterCookieSet(const std::string &method) {
  return method == "Network.setCookie" || method == "Network.setCookies" ||
         method == "Storage.setCookies";
}

bool IsValidCdpSessionId(const std::string &sessionId) {
  if (sessionId.size() > 256) {
    return false;
  }
  return std::all_of(sessionId.begin(), sessionId.end(),
                     [](unsigned char ch) {
                       return std::isalnum(ch) || ch == '-' || ch == '_' ||
                              ch == ':' || ch == '.';
                     });
}

bool IsAllowedValidationUrl(const std::string &url) {
  if (url.empty()) {
    return true;
  }
  if (url.size() > kMaxUrlBytes) {
    return false;
  }
  return url.rfind("https://", 0) == 0 || url.rfind("http://", 0) == 0;
}

std::string ToLowerAscii(std::string value) {
  std::transform(
      value.begin(), value.end(), value.begin(),
      [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return value;
}

bool IsAllowedDiagnosticProxyUrl(const std::string &proxy) {
  if (proxy.empty()) {
    return true;
  }
  if (proxy.size() > kMaxProxyUrlBytes) {
    return false;
  }
  const std::string lower = ToLowerAscii(proxy);
  const auto schemeEnd = lower.find("://");
  if (schemeEnd == std::string::npos || schemeEnd == 0) {
    return false;
  }
  const std::string scheme = lower.substr(0, schemeEnd);
  if (scheme != "socks5" && scheme != "socks5h" && scheme != "http" &&
      scheme != "https") {
    return false;
  }
  const auto authorityStart = schemeEnd + 3;
  const auto authorityEnd = proxy.find_first_of("/?#", authorityStart);
  if (authorityStart >= proxy.size() || authorityEnd == authorityStart) {
    return false;
  }
  const std::string authority =
      proxy.substr(authorityStart, authorityEnd == std::string::npos
                                       ? std::string::npos
                                       : authorityEnd - authorityStart);
  return !authority.empty() &&
         authority.find_first_of(" \t\r\n") == std::string::npos &&
         authority.front() != '@';
}

std::string RedactProxyUrl(std::string value) {
  value = TrimUtf8(std::move(value));
  const auto schemeEnd = value.find("://");
  if (schemeEnd == std::string::npos) {
    return value;
  }
  const auto authorityStart = schemeEnd + 3;
  const auto authorityEnd = value.find_first_of("/?#", authorityStart);
  const auto at = value.find('@', authorityStart);
  if (at == std::string::npos ||
      (authorityEnd != std::string::npos && at > authorityEnd)) {
    return value;
  }
  return value.substr(0, authorityStart) + "***:***@" + value.substr(at + 1);
}

std::string ProxyEndpointSummary(const std::string &proxy) {
  if (proxy.empty()) {
    return "直连 / 未配置代理";
  }
  const std::string redacted = RedactProxyUrl(proxy);
  const auto schemeEnd = redacted.find("://");
  std::string scheme = schemeEnd == std::string::npos
                           ? "unknown"
                           : redacted.substr(0, schemeEnd);
  const auto authorityStart =
      schemeEnd == std::string::npos ? 0 : schemeEnd + 3;
  const auto authorityEnd = redacted.find_first_of("/?#", authorityStart);
  std::string authority =
      redacted.substr(authorityStart, authorityEnd == std::string::npos
                                          ? std::string::npos
                                          : authorityEnd - authorityStart);
  const bool hasAuth = authority.find('@') != std::string::npos;
  if (hasAuth) {
    authority = authority.substr(authority.find('@') + 1);
  }
  return Format("{} (scheme={}, auth={}, endpoint={})",
                StringFromUtf8(redacted), StringFromUtf8(scheme),
                hasAuth ? "yes" : "no", StringFromUtf8(authority))
      .Utf8();
}

bool TryParseUint64(const std::string &value, std::uint64_t *out) {
  if (value.empty())
    return false;
  if (!std::all_of(value.begin(), value.end(),
                   [](unsigned char ch) { return std::isdigit(ch); })) {
    return false;
  }
  errno = 0;
  char *end = nullptr;
  const unsigned long long parsed = std::strtoull(value.c_str(), &end, 10);
  if (errno != 0 || end == value.c_str() || (end && *end != '\0')) {
    return false;
  }
  if (out)
    *out = static_cast<std::uint64_t>(parsed);
  return true;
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

void SetStringMember(rapidjson::Value &object, const char *name,
                     const std::string &value,
                     rapidjson::Document::AllocatorType &allocator) {
  if (object.HasMember(name)) {
    object.RemoveMember(name);
  }
  AddStringMember(object, name, value, allocator);
}

void SetIntMember(rapidjson::Value &object, const char *name, int value,
                  rapidjson::Document::AllocatorType &allocator) {
  if (object.HasMember(name)) {
    object.RemoveMember(name);
  }
  rapidjson::Value key(name, allocator);
  rapidjson::Value intValue(value);
  object.AddMember(key, intValue, allocator);
}

void AddEnvIdMember(rapidjson::Value &object, const char *name,
                    const std::string &envId, bool preferNumeric,
                    rapidjson::Document::AllocatorType &allocator) {
  if (object.HasMember(name)) {
    object.RemoveMember(name);
  }
  std::uint64_t numeric = 0;
  if (preferNumeric && TryParseUint64(envId, &numeric)) {
    object.AddMember(rapidjson::Value(name, allocator),
                     rapidjson::Value(numeric), allocator);
    return;
  }
  AddStringMember(object, name, envId, allocator);
}

struct McpHttpResult {
  bool ok = false;
  int status = 0;
  std::string body;
  std::string sessionId;
  std::string error;
  std::string contentType;
  std::unordered_map<std::string, std::string> headers;
};

const std::vector<const char *> &McpToolNames() {
  static const std::vector<const char *> tools = {
      "tabs",       "tab_groups", "navigate",   "snapshot",
      "diff",       "act",        "download",   "upload",
      "read",       "grep",       "screenshot", "pdf",
      "wait",       "windows",    "evaluate",   "run",
  };
  return tools;
}

std::string DefaultMcpToolArguments(const std::string &toolName) {
  if (toolName == "tabs")
    return R"({
  "action": "list"
})";
  if (toolName == "tab_groups")
    return R"({
  "action": "list"
})";
  if (toolName == "navigate")
    return R"({
  "page": 1,
  "action": "url",
  "url": "about:blank"
})";
  if (toolName == "snapshot" || toolName == "diff")
    return R"({
  "page": 1
})";
  if (toolName == "act")
    return R"({
  "page": 1,
  "kind": "click",
  "ref": "e1"
})";
  if (toolName == "download")
    return R"({
  "page": 1,
  "ref": "e1",
  "timeout": 15000
})";
  if (toolName == "upload")
    return R"({
  "page": 1,
  "ref": "e1",
  "files": []
})";
  if (toolName == "read")
    return R"({
  "page": 1,
  "format": "markdown",
  "includeLinks": true
})";
  if (toolName == "grep")
    return R"({
  "page": 1,
  "pattern": "OrbitBridge",
  "over": "content",
  "limit": 10
})";
  if (toolName == "screenshot")
    return R"({
  "page": 1,
  "format": "png",
  "fullPage": false
})";
  if (toolName == "pdf")
    return R"({
  "page": 1,
  "printBackground": true
})";
  if (toolName == "wait")
    return R"({
  "page": 1,
  "for": "selector",
  "value": "body",
  "timeout": 5000
})";
  if (toolName == "windows")
    return R"({
  "action": "list"
})";
  if (toolName == "evaluate")
    return R"json({
  "page": 1,
  "code": "return { href: location.href, title: document.title };",
  "timeout": 5000
})json";
  if (toolName == "run")
    return R"json({
  "code": "return { ok: true, title: document.title };",
  "timeout": 5000
})json";
  return "{}";
}

std::string BuildMcpInitializeJson() {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  AddStringMember(doc, "jsonrpc", "2.0", allocator);
  doc.AddMember("id", 1, allocator);
  AddStringMember(doc, "method", "initialize", allocator);

  rapidjson::Value params(rapidjson::kObjectType);
  AddStringMember(params, "protocolVersion", kMcpProtocolVersion, allocator);
  params.AddMember("capabilities", rapidjson::Value(rapidjson::kObjectType),
                   allocator);
  rapidjson::Value clientInfo(rapidjson::kObjectType);
  AddStringMember(clientInfo, "name", "brostu-mcp-test", allocator);
  AddStringMember(clientInfo, "version", "0.1.0", allocator);
  params.AddMember("clientInfo", clientInfo, allocator);
  doc.AddMember("params", params, allocator);
  return JsonToString(doc, true);
}

std::string BuildMcpToolsListJson() {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  AddStringMember(doc, "jsonrpc", "2.0", allocator);
  doc.AddMember("id", 2, allocator);
  AddStringMember(doc, "method", "tools/list", allocator);
  doc.AddMember("params", rapidjson::Value(rapidjson::kObjectType),
                allocator);
  return JsonToString(doc, true);
}

std::string BuildMcpJsonRpcJson(const std::string &method,
                                const std::string &paramsJson = "{}",
                                int id = 10, bool includeId = true) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  AddStringMember(doc, "jsonrpc", "2.0", allocator);
  if (includeId)
    doc.AddMember("id", id, allocator);
  AddStringMember(doc, "method", method, allocator);
  rapidjson::Document paramsDoc;
  rapidjson::Value params(rapidjson::kObjectType);
  if (!paramsJson.empty() &&
      !paramsDoc.Parse(paramsJson.data(), paramsJson.size()).HasParseError() &&
      paramsDoc.IsObject()) {
    params.CopyFrom(paramsDoc, allocator);
  }
  doc.AddMember("params", params, allocator);
  return JsonToString(doc, true);
}

std::string BuildMcpToolCallJson(const std::string &toolName,
                                 const rapidjson::Value &arguments) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  AddStringMember(doc, "jsonrpc", "2.0", allocator);
  doc.AddMember("id", 3, allocator);
  AddStringMember(doc, "method", "tools/call", allocator);

  rapidjson::Value params(rapidjson::kObjectType);
  AddStringMember(params, "name", toolName, allocator);
  rapidjson::Value argsCopy;
  argsCopy.CopyFrom(arguments, allocator);
  params.AddMember("arguments", argsCopy, allocator);
  doc.AddMember("params", params, allocator);
  return JsonToString(doc, true);
}

std::string BuildMcpHttpPreview(const std::string &method,
                                const std::string &path,
                                const std::string &sessionId,
                                const std::string &body,
                                const std::string &protocolVersion = {}) {
  std::ostringstream out;
  out << method << " " << path << "\n";
  out << "Accept: application/json, text/event-stream\n";
  if (!sessionId.empty()) {
    out << "Mcp-Session-Id: " << sessionId << "\n";
    if (!protocolVersion.empty())
      out << "Mcp-Protocol-Version: " << protocolVersion << "\n";
  }
  if (!body.empty())
    out << "Content-Type: application/json;charset=utf-8\n\n"
        << PrettyJsonOrRaw(body);
  return out.str();
}

std::uint16_t ResolveMcpPort() {
  const BroSDK::InitResponse response = BroSDK::Get().GetCachedInitResponse();
  if (response.hasPort && response.port > 0)
    return response.port;
  const BroSDK::SDKInit init = Config::Get().GetSDKInit();
  return init.port;
}

std::string HeaderValue(const McpHttpResult &result, const std::string &name) {
  const std::string wanted = ToLowerAscii(name);
  for (const auto &[key, value] : result.headers) {
    if (ToLowerAscii(key) == wanted)
      return value;
  }
  return {};
}

std::string NormalizeMcpManualScope(std::string scope) {
  scope = ToLowerAscii(TrimUtf8(std::move(scope)));
  if (scope.find("global") != std::string::npos)
    return "global";
  if (scope.find("query") != std::string::npos)
    return "query-alias";
  return "single-env";
}

std::string ScopeFromMcpPath(const std::string &path) {
  if (path.find("/sdk/v1/mcp?envId=") == 0)
    return "query-alias";
  if (path.rfind("/sdk/v1/mcp/env/", 0) == 0)
    return "single-env";
  if (path == "/sdk/v1/mcp" || path.rfind("/sdk/v1/mcp/", 0) == 0)
    return "global";
  return "single-env";
}

McpHttpResult SendMcpHttp(std::uint16_t port, const std::string &method,
                          const std::string &path, const std::string &body,
                          const std::string &sessionId,
                          const std::string &protocolVersion = {}) {
  McpHttpResult out;
  if (port == 0) {
    out.error = "SDK WebAPI 端口为空，请先用非 0 端口初始化 BroSDK。";
    return out;
  }

  httplib::Client client("127.0.0.1", static_cast<int>(port));
  client.set_connection_timeout(5, 0);
  client.set_read_timeout(kMcpDefaultHttpTimeoutSeconds, 0);
  client.set_write_timeout(kMcpDefaultHttpTimeoutSeconds, 0);

  httplib::Headers headers = {
      {"Accept", "application/json, text/event-stream, application/octet-stream"}};
  if (!sessionId.empty()) {
    headers.emplace("Mcp-Session-Id", sessionId);
    if (!protocolVersion.empty())
      headers.emplace("Mcp-Protocol-Version", protocolVersion);
  }

  httplib::Result result;
  if (method == "GET") {
    result = client.Get(path, headers);
  } else if (method == "DELETE") {
    result = client.Delete(path, headers);
  } else if (method == "OPTIONS") {
    result = client.Options(path, headers);
  } else if (method == "PUT") {
    headers.emplace("Content-Type", "application/json");
    result = client.Put(path, headers, body, "application/json;charset=utf-8");
  } else if (method == "POST") {
    headers.emplace("Content-Type", "application/json");
    result = client.Post(path, headers, body,
                         "application/json;charset=utf-8");
  } else {
    out.error = "unsupported MCP HTTP method";
    return out;
  }

  if (!result) {
    out.error = httplib::to_string(result.error());
    return out;
  }

  out.status = result->status;
  out.body = result->body;
  out.sessionId = result->get_header_value("Mcp-Session-Id");
  out.contentType = result->get_header_value("Content-Type");
  for (const auto &header : result->headers)
    out.headers.emplace(header.first, header.second);
  out.ok = out.status >= 200 && out.status < 300;
  rapidjson::Document doc;
  if (out.ok && !out.body.empty() &&
      !doc.Parse(out.body.data(), out.body.size()).HasParseError() &&
      doc.IsObject() && doc.HasMember("error")) {
    out.ok = false;
  }
  return out;
}

struct McpScriptProcessResult {
  int exitCode = -1;
  std::string output;
  std::string error;
};

std::string QuoteProcessArgument(std::string_view arg) {
  if (arg.empty())
    return "\"\"";
  const bool needsQuotes =
      arg.find_first_of(" \t\r\n\"") != std::string_view::npos;
  if (!needsQuotes)
    return std::string(arg);

  std::string out;
  out.reserve(arg.size() + 2);
  out.push_back('"');
  std::size_t backslashes = 0;
  for (const char ch : arg) {
    if (ch == '\\') {
      ++backslashes;
      continue;
    }
    if (ch == '"') {
      out.append(backslashes * 2 + 1, '\\');
      out.push_back('"');
      backslashes = 0;
      continue;
    }
    out.append(backslashes, '\\');
    backslashes = 0;
    out.push_back(ch);
  }
  out.append(backslashes * 2, '\\');
  out.push_back('"');
  return out;
}

std::string GetEnvironmentValueUtf8(const char *name) {
#if defined(_MSC_VER)
  char *value = nullptr;
  std::size_t size = 0;
  if (_dupenv_s(&value, &size, name) != 0 || !value)
    return {};
  std::string out(value);
  std::free(value);
  return out;
#else
  const char *value = std::getenv(name);
  return value ? std::string(value) : std::string{};
#endif
}

#if defined(_WIN32) || defined(_WIN64)
std::wstring Utf8ToWideForProcess(std::string_view value) {
  if (value.empty())
    return {};
  const int needed =
      MultiByteToWideChar(CP_UTF8, 0, value.data(),
                          static_cast<int>(value.size()), nullptr, 0);
  if (needed <= 0)
    return {};
  std::wstring out(static_cast<std::size_t>(needed), L'\0');
  const int written =
      MultiByteToWideChar(CP_UTF8, 0, value.data(),
                          static_cast<int>(value.size()), out.data(), needed);
  if (written <= 0)
    return {};
  out.resize(static_cast<std::size_t>(written));
  return out;
}

std::string WideToUtf8ForProcess(std::wstring_view value) {
  if (value.empty())
    return {};
  const int needed =
      WideCharToMultiByte(CP_UTF8, 0, value.data(),
                          static_cast<int>(value.size()), nullptr, 0, nullptr,
                          nullptr);
  if (needed <= 0)
    return {};
  std::string out(static_cast<std::size_t>(needed), '\0');
  const int written =
      WideCharToMultiByte(CP_UTF8, 0, value.data(),
                          static_cast<int>(value.size()), out.data(), needed,
                          nullptr, nullptr);
  if (written <= 0)
    return {};
  out.resize(static_cast<std::size_t>(written));
  return out;
}

std::string WindowsErrorMessage(DWORD errorCode) {
  LPWSTR buffer = nullptr;
  const DWORD length = FormatMessageW(
      FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
          FORMAT_MESSAGE_IGNORE_INSERTS,
      nullptr, errorCode, 0, reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
  std::string message =
      length && buffer ? WideToUtf8ForProcess(std::wstring_view(buffer, length))
                       : std::string{};
  if (buffer)
    LocalFree(buffer);
  message = TrimUtf8(std::move(message));
  if (message.empty())
    message = Format("Windows error {}", static_cast<unsigned long>(errorCode))
                  .Utf8();
  return message;
}
#endif

McpScriptProcessResult RunMcpScriptCommand(const std::string &command) {
  McpScriptProcessResult result;
#if defined(_WIN32) || defined(_WIN64)
  SECURITY_ATTRIBUTES security{};
  security.nLength = sizeof(security);
  security.bInheritHandle = TRUE;

  HANDLE readPipe = nullptr;
  HANDLE writePipe = nullptr;
  if (!CreatePipe(&readPipe, &writePipe, &security, 0)) {
    result.error = "创建脚本输出管道失败：" + WindowsErrorMessage(GetLastError());
    return result;
  }
  SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  startup.dwFlags = STARTF_USESTDHANDLES;
  HANDLE nullInput =
      CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                  &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  startup.hStdInput =
      nullInput != INVALID_HANDLE_VALUE ? nullInput : GetStdHandle(STD_INPUT_HANDLE);
  startup.hStdOutput = writePipe;
  startup.hStdError = writePipe;

  PROCESS_INFORMATION process{};
  std::wstring commandLine = Utf8ToWideForProcess(command);
  if (commandLine.empty()) {
    CloseHandle(readPipe);
    CloseHandle(writePipe);
    result.error = "脚本命令行 UTF-8 转换失败。";
    return result;
  }

  const BOOL created = CreateProcessW(
      nullptr, commandLine.data(), nullptr, nullptr, TRUE,
      CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process);
  if (nullInput != INVALID_HANDLE_VALUE)
    CloseHandle(nullInput);
  CloseHandle(writePipe);

  if (!created) {
    const DWORD errorCode = GetLastError();
    CloseHandle(readPipe);
    result.error = "启动 Python 脚本失败：" + WindowsErrorMessage(errorCode);
    return result;
  }

  char buffer[4096];
  DWORD bytesRead = 0;
  while (ReadFile(readPipe, buffer, sizeof(buffer), &bytesRead, nullptr) &&
         bytesRead > 0) {
    result.output.append(buffer, buffer + bytesRead);
  }
  CloseHandle(readPipe);

  WaitForSingleObject(process.hProcess, INFINITE);
  DWORD exitCode = 1;
  if (GetExitCodeProcess(process.hProcess, &exitCode))
    result.exitCode = static_cast<int>(exitCode);
  else
    result.error = "读取脚本退出码失败：" + WindowsErrorMessage(GetLastError());
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
#else
  (void)command;
  result.error = "当前平台暂未实现后台脚本执行。";
#endif
  return result;
}

std::string BuildMcpScriptEndpointUrl(std::uint16_t port,
                                      const std::string &envId) {
  return Format("http://127.0.0.1:{}/sdk/v1/mcp/env/{}", port,
                StringFromUtf8(envId))
      .Utf8();
}

std::string ResolveDefaultMcpScriptPath() {
  const dispatch::path::Path fileName =
      dispatch::path::FromUtf8(kDefaultMcpScriptFileName);

  const dispatch::path::Path executableDir = Config::Get().GetRootDir();
  if (!executableDir.empty()) {
    const dispatch::path::Path colocated =
        (executableDir / fileName).lexically_normal();
    if (dispatch::path::IsRegularFile(colocated))
      return dispatch::path::ToUtf8(colocated);
  }

  std::error_code ec;
  const dispatch::path::Path cwd = std::filesystem::current_path(ec);
  if (!ec && !cwd.empty()) {
    const dispatch::path::Path cwdScript = (cwd / fileName).lexically_normal();
    if (dispatch::path::IsRegularFile(cwdScript))
      return dispatch::path::ToUtf8(cwdScript);
  }
  return kDefaultMcpScriptFileName;
}

bool ContainsCommandOption(const std::string &args,
                           const std::string &optionName) {
  std::size_t pos = 0;
  while ((pos = args.find(optionName, pos)) != std::string::npos) {
    const bool beforeOk =
        pos == 0 || std::isspace(static_cast<unsigned char>(args[pos - 1]));
    const std::size_t end = pos + optionName.size();
    const bool afterOk =
        end == args.size() || args[end] == '=' ||
        std::isspace(static_cast<unsigned char>(args[end]));
    if (beforeOk && afterOk)
      return true;
    pos = end;
  }
  return false;
}

std::string BuildMcpScriptCommand(const std::string &scriptPath,
                                  const std::string &envId,
                                  std::uint16_t port,
                                  const std::string &sessionId,
                                  std::string extraArgs) {
  std::string python = TrimUtf8(GetEnvironmentValueUtf8("BROSTU_PYTHON"));
  if (python.empty())
    python = "python";
  const std::string mcpUrl = BuildMcpScriptEndpointUrl(port, envId);
  ReplaceAll(extraArgs, "\r", " ");
  ReplaceAll(extraArgs, "\n", " ");
  ReplaceAll(extraArgs, "{mcpUrl}", mcpUrl);
  ReplaceAll(extraArgs, "{envId}", envId);
  ReplaceAll(extraArgs, "{port}", std::to_string(port));
  ReplaceAll(extraArgs, "{sessionId}", sessionId);

  std::string command =
      QuoteProcessArgument(python) + " " + QuoteProcessArgument(scriptPath);
  if (!ContainsCommandOption(extraArgs, "--mcp-url"))
    command += " --mcp-url " + QuoteProcessArgument(mcpUrl);
  if (!ContainsCommandOption(extraArgs, "--bro-env-id"))
    command += " --bro-env-id " + QuoteProcessArgument(envId);
  if (!TrimUtf8(extraArgs).empty())
    command += " " + extraArgs;
  return command;
}

std::string RedactMcpScriptArgumentsForLog(const std::string &args) {
  const std::string trimmed = TrimUtf8(args);
  if (trimmed.empty())
    return "(none)";

  const std::string lower = ToLowerAscii(trimmed);
  for (const char *needle :
       {"api-key", "apikey", "authorization", "bearer", "cookie", "usersig",
        "user-sig", "token", "password", "secret"}) {
    if (lower.find(needle) != std::string::npos)
      return "[redacted: script arguments contain a sensitive option]";
  }
  constexpr std::size_t kMaxPreview = 4096;
  if (trimmed.size() > kMaxPreview)
    return trimmed.substr(0, kMaxPreview) + "...[truncated]";
  return trimmed;
}

const std::vector<const char *> &McpGlobalToolNames() {
  static const std::vector<const char *> tools = {
      "browser.cleanup", "browser.close",  "browser.install",
      "browser.open",    "browser.status", "env.create",
      "env.destroy",     "env.get",        "env.list",
      "env.resolve",     "env.update",     "mcp.endpoint",
      "sdk.health",      "sdk.info",       "task.get",
      "task.list",
  };
  return tools;
}

struct McpCaseRecord {
  std::string id;
  std::string suite;
  std::string title;
  std::string status = "pending";
  std::string capabilityStatus = "failed";
  long long elapsedMs = 0;
  std::string summary;
  std::string requestPreview;
  std::string responsePreview;
  std::vector<std::pair<std::string, bool>> assertions;
  std::vector<std::string> details;
};

struct McpDeterministicRunResult {
  bool ok = false;
  bool stopRequested = false;
  std::string startedAt;
  std::string finishedAt;
  std::string suite;
  std::string summary;
  std::string reportJson;
  std::string reportPath;
  std::vector<std::vector<std::string>> caseRows;
  std::vector<std::string> caseDetails;
};

struct McpSession {
  std::string path;
  std::string sessionId;
  std::string protocolVersion;
};

struct McpFixturePaths {
  std::filesystem::path dir;
  std::filesystem::path html;
  std::filesystem::path upload;
  std::string url;
};

thread_local std::shared_ptr<std::atomic_bool> g_mcpRunCancel;

std::string JsonStringMember(const rapidjson::Value &value,
                             const char *name) {
  if (!value.IsObject())
    return {};
  const auto it = value.FindMember(name);
  if (it == value.MemberEnd() || !it->value.IsString())
    return {};
  return std::string(it->value.GetString(), it->value.GetStringLength());
}

const rapidjson::Value *JsonObjectMember(const rapidjson::Value &value,
                                         const char *name) {
  if (!value.IsObject())
    return nullptr;
  const auto it = value.FindMember(name);
  if (it == value.MemberEnd() || !it->value.IsObject())
    return nullptr;
  return &it->value;
}

bool JsonNonNegativeIntegerMember(const rapidjson::Value &value,
                                  const char *name,
                                  std::uint64_t *out = nullptr) {
  if (!value.IsObject())
    return false;
  const auto it = value.FindMember(name);
  if (it == value.MemberEnd())
    return false;
  std::uint64_t parsed = 0;
  if (it->value.IsUint64()) {
    parsed = it->value.GetUint64();
  } else if (it->value.IsUint()) {
    parsed = it->value.GetUint();
  } else if (it->value.IsInt64()) {
    if (it->value.GetInt64() < 0)
      return false;
    parsed = static_cast<std::uint64_t>(it->value.GetInt64());
  } else if (it->value.IsInt()) {
    if (it->value.GetInt() < 0)
      return false;
    parsed = static_cast<std::uint64_t>(it->value.GetInt());
  } else {
    return false;
  }
  if (out)
    *out = parsed;
  return true;
}

const rapidjson::Value *McpStructuredContent(const rapidjson::Document &doc) {
  const auto *result = JsonObjectMember(doc, "result");
  if (!result)
    return nullptr;
  return JsonObjectMember(*result, "structuredContent");
}

bool McpHealthMetrics(const rapidjson::Value *structured,
                      std::uint64_t *queueDepth,
                      std::uint64_t *inflightToolCalls) {
  if (!structured || !structured->IsObject())
    return false;
  const rapidjson::Value *metrics = structured;
  std::uint64_t queue = 0;
  std::uint64_t inflight = 0;
  if (!JsonNonNegativeIntegerMember(*metrics, "queueDepth", &queue) ||
      !JsonNonNegativeIntegerMember(*metrics, "inflightToolCalls",
                                    &inflight)) {
    metrics = JsonObjectMember(*structured, "mcp");
    if (!metrics ||
        !JsonNonNegativeIntegerMember(*metrics, "queueDepth", &queue) ||
        !JsonNonNegativeIntegerMember(*metrics, "inflightToolCalls",
                                      &inflight)) {
      return false;
    }
  }
  if (queueDepth)
    *queueDepth = queue;
  if (inflightToolCalls)
    *inflightToolCalls = inflight;
  return true;
}

bool McpResultIsToolError(const rapidjson::Document &doc,
                          std::string *code = nullptr,
                          std::string *message = nullptr) {
  const auto *result = JsonObjectMember(doc, "result");
  if (!result)
    return false;
  const auto isError = result->FindMember("isError");
  if (isError == result->MemberEnd() || !isError->value.IsBool() ||
      !isError->value.GetBool()) {
    return false;
  }
  const auto *structured = JsonObjectMember(*result, "structuredContent");
  if (structured) {
    if (code)
      *code = JsonStringMember(*structured, "code");
    if (message)
      *message = JsonStringMember(*structured, "message");
  }
  return true;
}

bool McpEnvelopeHasError(const rapidjson::Document &doc, int *code = nullptr,
                         std::string *message = nullptr) {
  if (!doc.IsObject() || !doc.HasMember("error") || !doc["error"].IsObject())
    return false;
  const auto &error = doc["error"];
  if (code && error.HasMember("code") && error["code"].IsInt())
    *code = error["code"].GetInt();
  if (message && error.HasMember("message") && error["message"].IsString()) {
    message->assign(error["message"].GetString(),
                    error["message"].GetStringLength());
  }
  return true;
}

bool JsonFindPositiveIntByKey(const rapidjson::Value &value,
                              const std::vector<std::string> &keys,
                              int *out) {
  if (value.IsObject()) {
    for (const auto &key : keys) {
      const auto it = value.FindMember(key.c_str());
      if (it != value.MemberEnd() && it->value.IsInt() &&
          it->value.GetInt() > 0) {
        if (out)
          *out = it->value.GetInt();
        return true;
      }
    }
    for (auto it = value.MemberBegin(); it != value.MemberEnd(); ++it) {
      if (JsonFindPositiveIntByKey(it->value, keys, out))
        return true;
    }
  } else if (value.IsArray()) {
    for (const auto &item : value.GetArray()) {
      if (JsonFindPositiveIntByKey(item, keys, out))
        return true;
    }
  }
  return false;
}

std::vector<std::string> ExtractToolNames(const rapidjson::Document &doc) {
  std::vector<std::string> names;
  if (!doc.IsObject() || !doc.HasMember("result") ||
      !doc["result"].IsObject() || !doc["result"].HasMember("tools") ||
      !doc["result"]["tools"].IsArray()) {
    return names;
  }
  for (const auto &tool : doc["result"]["tools"].GetArray()) {
    if (tool.IsObject() && tool.HasMember("name") && tool["name"].IsString()) {
      names.emplace_back(tool["name"].GetString(),
                         tool["name"].GetStringLength());
    }
  }
  return names;
}

std::vector<std::string> ExtractResourceUris(const rapidjson::Document &doc) {
  std::vector<std::string> uris;
  if (!doc.IsObject() || !doc.HasMember("result") ||
      !doc["result"].IsObject() || !doc["result"].HasMember("resources") ||
      !doc["result"]["resources"].IsArray()) {
    return uris;
  }
  for (const auto &resource : doc["result"]["resources"].GetArray()) {
    if (resource.IsObject() && resource.HasMember("uri") &&
        resource["uri"].IsString()) {
      uris.emplace_back(resource["uri"].GetString(),
                        resource["uri"].GetStringLength());
    }
  }
  return uris;
}

struct McpArtifactInfo {
  std::string artifactId;
  std::string uri;
  std::string sha256;
  std::uint64_t size = 0;
};

bool ExtractArtifactInfoFromValue(const rapidjson::Value &value,
                                  McpArtifactInfo &out) {
  if (value.IsObject()) {
    const std::string artifactId = JsonStringMember(value, "artifactId");
    const std::string uri = JsonStringMember(value, "uri");
    const std::string sha = JsonStringMember(value, "sha256");
    std::uint64_t size = 0;
    if (value.HasMember("size") && value["size"].IsUint64())
      size = value["size"].GetUint64();
    else if (value.HasMember("bytes") && value["bytes"].IsUint64())
      size = value["bytes"].GetUint64();
    if (!artifactId.empty() || uri.find("/artifacts/") != std::string::npos) {
      out.artifactId = artifactId;
      out.uri = uri;
      out.sha256 = sha;
      out.size = size;
      if (out.artifactId.empty()) {
        const std::size_t pos = out.uri.rfind("/artifacts/");
        if (pos != std::string::npos)
          out.artifactId =
              out.uri.substr(pos + std::string("/artifacts/").size());
      }
      return !out.artifactId.empty();
    }
    for (auto it = value.MemberBegin(); it != value.MemberEnd(); ++it) {
      if (ExtractArtifactInfoFromValue(it->value, out))
        return true;
    }
  } else if (value.IsArray()) {
    for (const auto &item : value.GetArray()) {
      if (ExtractArtifactInfoFromValue(item, out))
        return true;
    }
  }
  return false;
}

bool ExtractArtifactInfo(const rapidjson::Document &doc, McpArtifactInfo &out) {
  if (!doc.IsObject())
    return false;
  return ExtractArtifactInfoFromValue(doc, out);
}

bool JsonFindStringByKey(const rapidjson::Value &value, const std::string &key,
                         std::string *out) {
  if (value.IsObject()) {
    const auto it = value.FindMember(key.c_str());
    if (it != value.MemberEnd() && it->value.IsString()) {
      if (out)
        out->assign(it->value.GetString(), it->value.GetStringLength());
      return true;
    }
    for (auto member = value.MemberBegin(); member != value.MemberEnd(); ++member) {
      if (JsonFindStringByKey(member->value, key, out))
        return true;
    }
  } else if (value.IsArray()) {
    for (const auto &item : value.GetArray()) {
      if (JsonFindStringByKey(item, key, out))
        return true;
    }
  }
  return false;
}

std::string Sha256Hex(const std::string &bytes) {
  return Cryption::SHA256(bytes);
}

std::string FirstResourceBlob(const rapidjson::Document &doc,
                              std::string *uri = nullptr) {
  if (!doc.IsObject() || !doc.HasMember("result") ||
      !doc["result"].IsObject() || !doc["result"].HasMember("contents") ||
      !doc["result"]["contents"].IsArray()) {
    return {};
  }
  for (const auto &content : doc["result"]["contents"].GetArray()) {
    if (!content.IsObject())
      continue;
    if (uri && content.HasMember("uri") && content["uri"].IsString()) {
      uri->assign(content["uri"].GetString(), content["uri"].GetStringLength());
    }
    if (content.HasMember("blob") && content["blob"].IsString()) {
      std::string decoded;
      const std::string encoded(content["blob"].GetString(),
                                content["blob"].GetStringLength());
      if (Cryption::Base64Decode(encoded, decoded))
        return decoded;
    }
  }
  return {};
}

bool ReadArtifactByHttp(std::uint16_t port, const McpSession &session,
                        const McpArtifactInfo &artifact,
                        std::string &bytes, std::string &sha256,
                        std::string *error) {
  if (artifact.artifactId.empty()) {
    if (error)
      *error = "artifactId is empty";
    return false;
  }
  std::uint64_t offset = 0;
  constexpr std::uint64_t kChunk = 64 * 1024;
  constexpr std::uint64_t kMaxBytes = 512ull * 1024ull * 1024ull;
  bytes.clear();
  for (int guard = 0; guard < 16384; ++guard) {
    const std::string path =
        session.path + "/artifacts/" + artifact.artifactId + "?offset=" +
        std::to_string(offset) + "&limit=" + std::to_string(kChunk);
    McpHttpResult chunk = SendMcpHttp(port, "GET", path, {}, session.sessionId,
                                     session.protocolVersion);
    if (chunk.status != 200) {
      if (error)
        *error = "artifact HTTP status " + std::to_string(chunk.status);
      return false;
    }
    if (chunk.body.empty() && HeaderValue(chunk, "X-BroSDK-Artifact-Eof") != "true") {
      if (error)
        *error = "empty non-eof chunk";
      return false;
    }
    bytes.append(chunk.body);
    offset += static_cast<std::uint64_t>(chunk.body.size());
    if (bytes.size() > kMaxBytes) {
      if (error)
        *error = "artifact read exceeded safety limit";
      return false;
    }
    if (HeaderValue(chunk, "X-BroSDK-Artifact-Eof") == "true")
      break;
  }
  sha256 = Sha256Hex(bytes);
  return true;
}

bool ToolNamesEqual(const std::vector<std::string> &actual,
                    const std::vector<const char *> &expected) {
  if (actual.size() != expected.size())
    return false;
  for (std::size_t i = 0; i < expected.size(); ++i) {
    if (actual[i] != expected[i])
      return false;
  }
  return true;
}

bool ToolNameSetsEqual(const std::vector<std::string> &actual,
                       const std::vector<const char *> &expected) {
  if (actual.size() != expected.size())
    return false;
  std::unordered_set<std::string> actualSet(actual.begin(), actual.end());
  if (actualSet.size() != actual.size())
    return false;
  for (const char *name : expected) {
    if (actualSet.find(name) == actualSet.end())
      return false;
  }
  return true;
}

std::string JoinToolNames(const std::vector<std::string> &names) {
  std::ostringstream out;
  for (std::size_t i = 0; i < names.size(); ++i) {
    if (i)
      out << ", ";
    out << names[i];
  }
  return out.str();
}

bool ContainsToolName(const std::vector<const char *> &tools,
                      const std::string &name) {
  return std::any_of(tools.begin(), tools.end(),
                     [&](const char *tool) { return name == tool; });
}

bool ToolsHaveObjectSchemas(const rapidjson::Document &doc,
                            const std::vector<const char *> &expected,
                            std::string *error,
                            bool forbidEnvIdArgument = true) {
  if (!doc.IsObject() || !doc.HasMember("result") ||
      !doc["result"].IsObject() || !doc["result"].HasMember("tools") ||
      !doc["result"]["tools"].IsArray()) {
    if (error)
      *error = "tools/list result.tools is missing";
    return false;
  }
  for (const auto &tool : doc["result"]["tools"].GetArray()) {
    if (!tool.IsObject() || !tool.HasMember("name") ||
        !tool["name"].IsString()) {
      continue;
    }
    const std::string name{tool["name"].GetString(),
                           tool["name"].GetStringLength()};
    if (!ContainsToolName(expected, name))
      continue;
    const auto schema = tool.FindMember("inputSchema");
    if (schema == tool.MemberEnd() || !schema->value.IsObject() ||
        JsonStringMember(schema->value, "type") != "object") {
      if (error)
        *error = "tool " + name + " inputSchema is not an object";
      return false;
    }
    const auto additional = schema->value.FindMember("additionalProperties");
    if (additional == schema->value.MemberEnd() ||
        !additional->value.IsBool() || additional->value.GetBool()) {
      if (error)
        *error = "tool " + name + " allows additionalProperties";
      return false;
    }
    const auto properties = schema->value.FindMember("properties");
    if (properties != schema->value.MemberEnd() && properties->value.IsObject()) {
      for (const char *forbidden : {"sessionId", "targetId", "debugPort",
                                    "remoteDebuggingPort"}) {
        if (properties->value.HasMember(forbidden)) {
          if (error)
            *error = "tool " + name + " exposes hidden argument " + forbidden;
          return false;
        }
      }
      if (forbidEnvIdArgument && properties->value.HasMember("envId")) {
        if (error)
          *error = "tool " + name + " exposes hidden argument envId";
        return false;
      }
    }
  }
  return true;
}

std::string ExtractSnapshotText(const rapidjson::Document &doc) {
  const auto *structured = McpStructuredContent(doc);
  if (!structured || !structured->IsObject() || !structured->HasMember("snapshot") ||
      !(*structured)["snapshot"].IsString()) {
    return {};
  }
  return std::string((*structured)["snapshot"].GetString(),
                     (*structured)["snapshot"].GetStringLength());
}

std::string FindBrowserOsRefByText(const std::string &snapshot,
                                   const std::string &needle) {
  const std::string lowerNeedle = ToLowerAscii(needle);
  std::istringstream input(snapshot);
  std::string line;
  while (std::getline(input, line)) {
    const std::string lowerLine = ToLowerAscii(line);
    if (lowerLine.find(lowerNeedle) == std::string::npos)
      continue;
    const std::size_t pos = line.find("[ref=e");
    if (pos == std::string::npos)
      continue;
    const std::size_t start = pos + 5; // after "[ref="
    std::size_t end = start;
    while (end < line.size() &&
           (line[end] == 'e' ||
            std::isdigit(static_cast<unsigned char>(line[end])))) {
      ++end;
    }
    if (end > start && end < line.size() && line[end] == ']')
      return line.substr(start, end - start);
  }
  return {};
}

bool SnapshotRefsAreBrowserOsStyle(const std::string &snapshot,
                                   std::string *error) {
  std::istringstream input(snapshot);
  std::string line;
  while (std::getline(input, line)) {
    std::size_t pos = 0;
    while ((pos = line.find("[ref=", pos)) != std::string::npos) {
      const std::size_t close = line.find(']', pos);
      if (close == std::string::npos) {
        if (error)
          *error = "unterminated ref token";
        return false;
      }
      const std::string token = line.substr(pos, close - pos + 1);
      if (token.size() < 8 || token.rfind("[ref=e", 0) != 0) {
        if (error)
          *error = "invalid ref token " + token;
        return false;
      }
      for (std::size_t i = 6; i + 1 < token.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(token[i]))) {
          if (error)
            *error = "invalid ref token " + token;
          return false;
        }
      }
      if (TrimUtf8(line).rfind("-", 0) != 0) {
        if (error)
          *error = "ref token is not on an element line";
        return false;
      }
      pos = close + 1;
    }
  }
  return true;
}

bool StructuredHasOnlyKeys(const rapidjson::Value &value,
                           const std::vector<const char *> &allowed,
                           std::string *error) {
  if (!value.IsObject()) {
    if (error)
      *error = "structuredContent is not an object";
    return false;
  }
  for (auto it = value.MemberBegin(); it != value.MemberEnd(); ++it) {
    const std::string key(it->name.GetString(), it->name.GetStringLength());
    if (!ContainsToolName(allowed, key)) {
      if (error)
        *error = "unexpected structuredContent key " + key;
      return false;
    }
  }
  return true;
}

std::vector<std::string> FindForbiddenPublicTokens(const std::string &text) {
  std::vector<std::string> issues;
  const std::string lower = ToLowerAscii(text);
  for (const char *token :
       {"broref", "\"sessionid\"", "\"targetid\"", "\"downloadid\"",
        "\"browseros_refs\"", "\"refs\"", "remote_debugging_port",
        "remotedebuggingport", "websocketdebuggerurl", "\"debugport\"",
        "\"debuggingport\"", "\"guid\"", "\"downloadguid\"",
        "\"cookie\"", "\"cookies\"", "\"token\"", "\"authorization\"",
        "\"apikey\"", "\"api_key\"", "\"usersig\"", "\"user_sig\"",
        "\"password\"", "\"secret\"", "\"proxy_password\"",
        "\"proxypassword\""}) {
    if (lower.find(token) != std::string::npos)
      issues.push_back(token);
  }
  if (lower.find("://") != std::string::npos &&
      (lower.find("@") != std::string::npos ||
       lower.find("proxy") != std::string::npos)) {
    issues.push_back("possible proxy credential/url");
  }
  bool windowsDrivePath = false;
  for (std::size_t i = 0; i + 2 < lower.size(); ++i) {
    if (std::isalpha(static_cast<unsigned char>(lower[i])) &&
        lower[i + 1] == ':' &&
        (lower[i + 2] == '/' || lower[i + 2] == '\\')) {
      windowsDrivePath = true;
      break;
    }
  }
  if (lower.find("\\\\") != std::string::npos || windowsDrivePath ||
      lower.find("/users/") != std::string::npos ||
      lower.find("/tmp/") != std::string::npos ||
      lower.find("/var/") != std::string::npos) {
    issues.push_back("possible full local path");
  }
  return issues;
}

bool LooksLikeBasenameOnly(const std::string &value) {
  return !value.empty() && value.find('/') == std::string::npos &&
         value.find('\\') == std::string::npos &&
         value.find(':') == std::string::npos;
}

bool IsGlobalAdminOptionalToolError(const std::string &code) {
  const std::string normalized = ToLowerAscii(code);
  return normalized == "unsupported_capability" ||
         normalized == "forbidden" ||
         normalized == "permission_denied" ||
         normalized == "access_denied" ||
         normalized == "not_authorized" ||
         normalized == "authorization_failed" ||
         normalized == "backend_denied" ||
         normalized == "backend_rejected";
}

void AddCaseAssertion(McpCaseRecord &record, const std::string &name,
                      bool passed, const std::string &detail = {}) {
  record.assertions.emplace_back(name, passed);
  if (!detail.empty())
    record.details.push_back(name + ": " + detail);
  if (!passed)
    throw std::runtime_error(detail.empty() ? name : name + ": " + detail);
}

std::string EncodeFileUrlPath(const std::string &path) {
  std::ostringstream out;
  for (const unsigned char ch : path) {
    if (std::isalnum(ch) || ch == '/' || ch == ':' || ch == '-' || ch == '_' ||
        ch == '.' || ch == '~') {
      out << static_cast<char>(ch);
    } else {
      out << '%' << std::uppercase << std::hex << std::setw(2)
          << std::setfill('0') << static_cast<int>(ch) << std::nouppercase
          << std::dec;
    }
  }
  return out.str();
}

std::string FileUrlFromPath(const std::filesystem::path &path) {
  std::filesystem::path absolute = std::filesystem::absolute(path);
  std::string generic = absolute.generic_string();
  return "file:///" + EncodeFileUrlPath(generic);
}

std::string PathForJson(const std::filesystem::path &path) {
  return std::filesystem::absolute(path).generic_string();
}

std::string NormalizeMcpSuiteName(std::string suite) {
  suite = ToLowerAscii(TrimUtf8(std::move(suite)));
  if (suite.empty() || suite == "all" || suite == "run all" ||
      suite == "全部" || suite == "all suites") {
    return "all";
  }
  if (suite == "global" || suite == "global management" ||
      suite == "global mcp") {
    return "global";
  }
  if (suite == "single" || suite == "single-env browseros" ||
      suite == "single-env" || suite == "browseros") {
    return "single";
  }
  if (suite == "global lifecycle" || suite == "global-lifecycle" ||
      suite == "lifecycle") {
    return "global-lifecycle";
  }
  if (suite == "protocol" || suite == "protocol & http" ||
      suite == "protocol-http") {
    return "protocol";
  }
  if (suite == "resources" || suite == "resources & artifacts" ||
      suite == "artifact" || suite == "artifacts") {
    return "resources";
  }
  if (suite == "global admin (crud)" || suite == "global admin" ||
      suite == "globaladmin" || suite == "global-admin") {
    return "globaladmin";
  }
  if (suite == "concurrency" || suite == "bounded concurrency") {
    return "concurrency";
  }
  return suite;
}

McpFixturePaths GenerateMcpFixtureFiles(const std::string &uploadOverride) {
  McpFixturePaths fixture;
  fixture.dir = std::filesystem::current_path() / "out" / "brostu-mcp-fixtures";
  std::filesystem::create_directories(fixture.dir);
  fixture.html = fixture.dir / "workflow.html";
  fixture.upload = uploadOverride.empty()
                       ? fixture.dir / "upload-fixture.txt"
                       : std::filesystem::path(uploadOverride);

  if (fixture.upload.has_parent_path())
    std::filesystem::create_directories(fixture.upload.parent_path());
  if (uploadOverride.empty() || !std::filesystem::exists(fixture.upload)) {
    std::ofstream upload(fixture.upload, std::ios::binary);
    if (!upload)
      throw std::runtime_error("failed to create upload fixture: " +
                               PathForJson(fixture.upload));
    upload << "BroSTU MCP deterministic upload fixture\n"
           << "OrbitBridge upload checkpoint\n";
  }

  std::ofstream html(fixture.html, std::ios::binary);
  if (!html)
    throw std::runtime_error("failed to create html fixture: " +
                             PathForJson(fixture.html));
  html << R"HTML(<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <title>BroSTU MCP Fixture</title>
  <style>
    body{font-family:Arial,sans-serif;margin:0;background:#f5f7fb;color:#101827}
    main{max-width:980px;margin:0 auto;padding:28px}
    .panel{background:#fff;border:1px solid #cfd7e6;border-radius:6px;margin:18px 0;padding:18px}
    label{display:block;font-weight:600;margin:10px 0}
    input,select,button{font:inherit;padding:10px;border:1px solid #9fb0c8;border-radius:4px}
    input,select{width:100%;box-sizing:border-box}
    button{background:#2563eb;color:#fff;border-color:#1d4ed8;cursor:pointer}
    .results{display:grid;grid-template-columns:repeat(3,1fr);gap:12px;margin-top:14px}
    .card{border:1px solid #d8e0ef;border-radius:6px;padding:12px}
    .long{min-height:780px}
    #result{font-weight:600;color:#0f766e}
  </style>
</head>
<body>
<main>
  <header>
    <p>OrbitBridge operations console</p>
    <h1>BroSTU MCP Deterministic Order Desk</h1>
    <p>Deterministic fixture for the BrowserOS-aligned public MCP tool surface.</p>
  </header>
  <section id="detail-workspace" class="panel" hidden>
    <h2>Secondary detail workspace</h2>
    <p>This tab verifies tab creation, target switching, evaluation, and stale page cleanup.</p>
  </section>
  <section class="panel">
    <label>Product Search
      <input id="product-search" aria-label="Product Search" autocomplete="off" placeholder="Search catalog">
    </label>
    <div id="results" class="results" aria-live="polite"></div>
  </section>
  <section class="panel">
    <h2>Order form</h2>
    <form id="order-form">
      <label>Customer Name
        <input id="customer-name" aria-label="Customer Name" autocomplete="off" required>
      </label>
      <label>Priority Select
        <select id="priority" aria-label="Priority Select">
          <option value="standard">Standard</option>
          <option value="rush">Rush</option>
          <option value="overnight">Overnight</option>
        </select>
      </label>
      <label><input id="terms" aria-label="Accept Terms" type="checkbox"> Accept Terms</label>
      <label>Upload Receipt
        <input id="receipt-file" aria-label="Upload Receipt" type="file">
      </label>
      <button id="submit-order" aria-label="Submit Order" type="submit">Submit Order</button>
    </form>
    <p id="selected-product">Selected product: none</p>
    <p id="result" aria-live="polite">Waiting for order submission.</p>
    <a id="download-receipt" aria-label="Download Receipt" download="brostu-mcp-receipt.txt">Download Receipt</a>
  </section>
  <section class="panel long">
    <h2>Fulfillment timeline</h2>
    <p>OrbitBridge checkpoint alpha</p>
    <p>Inventory review beta</p>
    <p>Fraud review gamma</p>
    <p>Shipment handoff delta</p>
    <p>Customer confirmation epsilon</p>
    <p id="delayed-ready" hidden>Delayed fulfillment checkpoint ready</p>
  </section>
</main>
<script>
const products=[
  {name:"Invoice Alpha",desc:"OrbitBridge invoice package with deterministic reconciliation copy."},
  {name:"Profile Beta",desc:"Chromium profile bundle for browser automation readiness."},
  {name:"Resource Gamma",desc:"Download and artifact validation material for MCP clients."}
];
let selectedProduct="none";
function render(filter=""){
  const root=document.querySelector("#results");
  root.textContent="";
  const items=products.filter(p=>(p.name+" "+p.desc).toLowerCase().includes(filter.toLowerCase()));
  for(const p of items){
    const card=document.createElement("article");
    card.className="card";
    card.innerHTML=`<h3>${p.name}</h3><p>${p.desc}</p>`;
    const button=document.createElement("button");
    button.type="button";
    button.textContent=`Open Detail ${p.name}`;
    button.setAttribute("aria-label",`Open Detail ${p.name}`);
    button.addEventListener("click",()=>{
      selectedProduct=p.name;
      document.querySelector("#selected-product").textContent=`Selected product: ${p.name}`;
    });
    card.appendChild(button);
    root.appendChild(card);
  }
}
document.querySelector("#product-search").addEventListener("input",e=>render(e.target.value));
document.querySelector("#download-receipt").href="data:text/plain;charset=utf-8,"+
  encodeURIComponent("BroSTU MCP receipt\nOrbitBridge deterministic download\n");
document.querySelector("#order-form").addEventListener("submit",e=>{
  e.preventDefault();
  const customer=document.querySelector("#customer-name").value;
  const priority=document.querySelector("#priority").value;
  const terms=document.querySelector("#terms").checked;
  const files=document.querySelector("#receipt-file").files.length;
  document.querySelector("#result").textContent=
    `Order submitted for ${customer} priority ${priority} terms ${terms} files=${files}`;
});
window.__BROSTU_MCP_FIXTURE__={
  summary(){
    return {
      customer:document.querySelector("#customer-name").value,
      priority:document.querySelector("#priority").value,
      terms:document.querySelector("#terms").checked,
      selectedProduct,
      result:document.querySelector("#result").textContent
    };
  }
};
if(location.hash==="#detail")document.querySelector("#detail-workspace").hidden=false;
render();
setTimeout(()=>{document.querySelector("#delayed-ready").hidden=false;},600);
</script>
</body>
</html>
)HTML";
  html.close();
  fixture.url = FileUrlFromPath(fixture.html);
  return fixture;
}

std::string BuildToolCallBody(const std::string &toolName,
                              const std::string &argumentsJson,
                              int id = 3) {
  rapidjson::Document args;
  if (!ParseJsonDocument(argumentsJson.empty() ? "{}" : argumentsJson, args) ||
      !args.IsObject()) {
    args.SetObject();
  }
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  AddStringMember(doc, "jsonrpc", "2.0", allocator);
  doc.AddMember("id", id, allocator);
  AddStringMember(doc, "method", "tools/call", allocator);
  rapidjson::Value params(rapidjson::kObjectType);
  AddStringMember(params, "name", toolName, allocator);
  rapidjson::Value argsCopy;
  argsCopy.CopyFrom(args, allocator);
  params.AddMember("arguments", argsCopy, allocator);
  doc.AddMember("params", params, allocator);
  return JsonToString(doc, true);
}

McpHttpResult RunMcpRequest(std::uint16_t port, McpCaseRecord &record,
                            const std::string &method,
                            const std::string &path,
                            const std::string &body,
                            const std::string &sessionId,
                            const std::string &protocolVersion = {}) {
  record.requestPreview =
      BuildMcpHttpPreview(method, path, sessionId, body, protocolVersion);
  McpHttpResult result =
      SendMcpHttp(port, method, path, body, sessionId, protocolVersion);
  std::ostringstream response;
  response << "HTTP status: " << result.status << "\n";
  if (!result.sessionId.empty())
    response << "Mcp-Session-Id: " << result.sessionId << "\n";
  if (!result.error.empty())
    response << "transport error: " << result.error << "\n";
  response << "\n";
  response << (result.body.empty() ? std::string("(empty response)")
                                 : PrettyJsonOrRaw(result.body));
  record.responsePreview = response.str();
  return result;
}

rapidjson::Document ParseMcpEnvelope(McpCaseRecord &record,
                                     const McpHttpResult &result) {
  AddCaseAssertion(record, "http.2xx", result.status >= 200 && result.status < 300,
                   std::to_string(result.status));
  rapidjson::Document doc;
  AddCaseAssertion(record, "json.parse", ParseJsonDocument(result.body, doc),
                   "response is not valid JSON");
  AddCaseAssertion(record, "jsonrpc.2.0",
                   doc.IsObject() && JsonStringMember(doc, "jsonrpc") == "2.0");
  AddCaseAssertion(record, "jsonrpc.no_error",
                   doc.IsObject() && !doc.HasMember("error"),
                   doc.HasMember("error") ? PrettyJsonOrRaw(result.body) : "");
  return doc;
}

McpSession InitializeMcpSession(std::uint16_t port, McpCaseRecord &record,
                                const std::string &path) {
  McpSession session;
  session.path = path;
  McpHttpResult init =
      RunMcpRequest(port, record, "POST", path, BuildMcpInitializeJson(), {});
  rapidjson::Document doc = ParseMcpEnvelope(record, init);
  AddCaseAssertion(record, "session.header", !init.sessionId.empty());
  AddCaseAssertion(record, "initialize.result",
                   doc.HasMember("result") && doc["result"].IsObject());
  session.sessionId = init.sessionId;
  std::string resultProtocolVersion;
  if (doc.IsObject() && doc.HasMember("result") && doc["result"].IsObject()) {
    resultProtocolVersion =
        JsonStringMember(doc["result"], "protocolVersion");
  }
  session.protocolVersion = HeaderValue(init, "Mcp-Protocol-Version");
  AddCaseAssertion(record, "initialize.protocol_consistent",
                   !session.protocolVersion.empty() &&
                       session.protocolVersion == resultProtocolVersion,
                   "header=" + session.protocolVersion +
                       " result=" + resultProtocolVersion);
  AddCaseAssertion(record, "initialize.protocol_header",
                   !session.protocolVersion.empty());
  if (!session.sessionId.empty() && !session.protocolVersion.empty()) {
    const McpHttpResult initialized = SendMcpHttp(
        port, "POST", path,
        R"({"jsonrpc":"2.0","method":"notifications/initialized","params":{}})",
        session.sessionId, session.protocolVersion);
    AddCaseAssertion(record, "initialize.notification",
                     initialized.status == 202 && initialized.body.empty(),
                     std::to_string(initialized.status));
    if (initialized.status != 202)
      session.sessionId.clear();
  }
  return session;
}

rapidjson::Document ListMcpTools(std::uint16_t port, McpCaseRecord &record,
                                 const McpSession &session) {
  McpHttpResult response = RunMcpRequest(
      port, record, "POST", session.path, BuildMcpToolsListJson(),
      session.sessionId, session.protocolVersion);
  return ParseMcpEnvelope(record, response);
}

rapidjson::Document CallMcpTool(std::uint16_t port, McpCaseRecord &record,
                                const McpSession &session,
                                const std::string &toolName,
                                const std::string &argumentsJson,
                                bool allowToolError = false) {
  McpHttpResult response =
      RunMcpRequest(port, record, "POST", session.path,
                    BuildToolCallBody(toolName, argumentsJson), session.sessionId,
                    session.protocolVersion);
  rapidjson::Document doc = ParseMcpEnvelope(record, response);
  if (!allowToolError) {
    std::string code;
    std::string message;
    AddCaseAssertion(record, "tool.not_error",
                     !McpResultIsToolError(doc, &code, &message),
                     code.empty() ? message : code + " " + message);
  }
  return doc;
}

void CloseMcpSessionBestEffort(std::uint16_t port, const McpSession &session) {
  if (session.path.empty() || session.sessionId.empty())
    return;
  SendMcpHttp(port, "DELETE", session.path, {}, session.sessionId,
              session.protocolVersion);
}

void ExpectJsonRpcError(McpCaseRecord &record, const McpHttpResult &result,
                        int expectedCode) {
  rapidjson::Document doc;
  AddCaseAssertion(record, "json.parse", ParseJsonDocument(result.body, doc),
                   "response is not valid JSON");
  int code = 0;
  std::string message;
  AddCaseAssertion(record, "jsonrpc.is_error",
                   McpEnvelopeHasError(doc, &code, &message), result.body);
  AddCaseAssertion(record, "jsonrpc.error_code", code == expectedCode,
                   "expected " + std::to_string(expectedCode) + ", got " +
                       std::to_string(code) + " " + message);
}

void ExpectToolError(McpCaseRecord &record, const rapidjson::Document &doc,
                     const std::string &expectedCode) {
  std::string code;
  std::string message;
  AddCaseAssertion(record, "tool.is_error",
                   McpResultIsToolError(doc, &code, &message),
                   "expected " + expectedCode);
  AddCaseAssertion(record, "tool.error_code", code == expectedCode,
                   "expected " + expectedCode + ", got " + code);
}

void AssertNoForbiddenPublicTokens(McpCaseRecord &record,
                                   const std::string &body) {
  const auto issues = FindForbiddenPublicTokens(body);
  AddCaseAssertion(record, "public.no_internal_handles", issues.empty(),
                   JoinToolNames(issues));
}

template <class Fn>
void RunMcpCase(std::vector<McpCaseRecord> &cases, const std::string &id,
                const std::string &suite, const std::string &title, Fn &&fn) {
  if (g_mcpRunCancel && g_mcpRunCancel->load()) {
    McpCaseRecord record;
    record.id = id;
    record.suite = suite;
    record.title = title;
    record.status = "skipped";
    record.capabilityStatus = "skipped";
    record.summary = "cancelled before case start";
    cases.push_back(std::move(record));
    return;
  }
  McpCaseRecord record;
  record.id = id;
  record.suite = suite;
  record.title = title;
  const auto started = std::chrono::steady_clock::now();
  try {
    fn(record);
    if (record.status == "pending")
      record.status = "passed";
    if (record.capabilityStatus == "failed")
      record.capabilityStatus =
          record.status == "unsupported" ? "unsupported" : "passed";
    if (record.summary.empty())
      record.summary = record.status == "unsupported" ? "unsupported" : "ok";
  } catch (const std::exception &ex) {
    record.status = "failed";
    record.capabilityStatus = "failed";
    record.summary = ex.what();
    record.details.push_back(std::string("failure: ") + ex.what());
  }
  record.elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                         std::chrono::steady_clock::now() - started)
                         .count();
  cases.push_back(std::move(record));
}

template <class Fn>
void RunMcpCase(std::vector<McpCaseRecord> &cases, const std::string &id,
                const std::string &suite, const std::string &title,
                const std::shared_ptr<std::atomic_bool> &cancel, Fn &&fn) {
  if (cancel && cancel->load()) {
    McpCaseRecord record;
    record.id = id;
    record.suite = suite;
    record.title = title;
    record.status = "skipped";
    record.capabilityStatus = "skipped";
    record.summary = "cancelled before case start";
    cases.push_back(std::move(record));
    return;
  }
  RunMcpCase(cases, id, suite, title, std::forward<Fn>(fn));
}

std::string MakeMcpReportJson(const McpDeterministicRunResult &result,
                              const std::vector<McpCaseRecord> &cases,
                              std::uint16_t port) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  AddStringMember(doc, "schemaVersion", "brostu-mcp-workbench-v2", allocator);
  doc.AddMember("ok", result.ok, allocator);
  AddStringMember(doc, "startedAt", result.startedAt, allocator);
  AddStringMember(doc, "finishedAt", result.finishedAt, allocator);
  doc.AddMember("sdkPort", port, allocator);
  AddStringMember(doc, "suite", result.suite, allocator);
  doc.AddMember("stopRequested", result.stopRequested, allocator);

  int passed = 0;
  int failed = 0;
  int unsupported = 0;
  int skipped = 0;
  int sensitiveLeaks = 0;
  std::unordered_map<std::string, std::array<int, 5>> suiteCounts;
  rapidjson::Value unsupportedTools(rapidjson::kArrayType);
  rapidjson::Value caseArray(rapidjson::kArrayType);
  rapidjson::Value failures(rapidjson::kArrayType);

  bool singleTools16 = false;
  bool globalTools16 = false;
  bool protocolSseStub = false;
  bool promptsAndLoggingLocked = false;
  bool singleHealthQueueMetricsGapRecorded = false;
  bool sessionChurnPassed = false;
  bool queueMetricsPassed = false;
  bool crossSessionIsolationPassed = false;
  bool browserCleanupConfirmGapRecorded = false;
  for (const auto &item : cases) {
    if (item.status == "passed")
      ++passed;
    else if (item.status == "unsupported")
      ++unsupported;
    else if (item.status == "skipped")
      ++skipped;
    else
      ++failed;

    auto &suite = suiteCounts[item.suite];
    ++suite[0];
    if (item.status == "passed")
      ++suite[1];
    else if (item.status == "failed")
      ++suite[2];
    else if (item.status == "unsupported")
      ++suite[3];
    else if (item.status == "skipped")
      ++suite[4];

    if (item.id == "single.tools.list" && item.status == "passed")
      singleTools16 = true;
    if (item.id == "global.tools.list" && item.status == "passed")
      globalTools16 = true;
    if (item.id == "protocol.sse-stream-stub" && item.status == "passed")
      protocolSseStub = true;
    if (item.id == "concurrency.queue-metrics" && item.status == "passed")
      queueMetricsPassed = true;
    if (item.id == "resources.cross-session-forbidden" &&
        item.status == "passed")
      crossSessionIsolationPassed = true;
    if (item.id == "globaladmin.browser-cleanup-guard" &&
        item.status == "passed")
      browserCleanupConfirmGapRecorded = true;
    if ((item.id == "protocol.prompts-list" ||
         item.id == "protocol.logging-set-level") &&
        item.status != "passed") {
      promptsAndLoggingLocked = false;
    }
    if (item.id == "protocol.prompts-list" && item.status == "passed") {
      promptsAndLoggingLocked = std::any_of(
          cases.begin(), cases.end(), [](const auto &c) {
            return c.id == "protocol.logging-set-level" &&
                   c.status == "passed";
          });
    }
    if (item.id == "protocol.single-health-http" && item.status == "passed")
      singleHealthQueueMetricsGapRecorded = true;
    if (item.id == "concurrency.session-churn" && item.status == "passed")
      sessionChurnPassed = true;
    if (item.status == "unsupported") {
      rapidjson::Value u(rapidjson::kObjectType);
      AddStringMember(u, "caseId", item.id, allocator);
      AddStringMember(u, "reason", item.summary, allocator);
      unsupportedTools.PushBack(u, allocator);
    }
    if (item.status == "failed") {
      failures.PushBack(rapidjson::Value(item.summary.c_str(), allocator),
                        allocator);
    }
    for (const auto &[name, ok] : item.assertions) {
      if (!ok && name == "public.no_internal_handles")
        ++sensitiveLeaks;
    }

    rapidjson::Value c(rapidjson::kObjectType);
    AddStringMember(c, "id", item.id, allocator);
    AddStringMember(c, "suite", item.suite, allocator);
    AddStringMember(c, "title", item.title, allocator);
    AddStringMember(c, "status", item.status, allocator);
    AddStringMember(c, "capabilityStatus", item.capabilityStatus, allocator);
    c.AddMember("elapsedMs",
                rapidjson::Value().SetInt64(
                    static_cast<std::int64_t>(item.elapsedMs)),
                allocator);
    AddStringMember(c, "summary", item.summary, allocator);
    rapidjson::Value assertions(rapidjson::kArrayType);
    for (const auto &[name, ok] : item.assertions) {
      rapidjson::Value a(rapidjson::kObjectType);
      AddStringMember(a, "name", name, allocator);
      a.AddMember("passed", ok, allocator);
      assertions.PushBack(a, allocator);
    }
    c.AddMember("assertions", assertions, allocator);
    caseArray.PushBack(c, allocator);
  }

  rapidjson::Value suites(rapidjson::kArrayType);
  const std::vector<std::string> suiteOrder = {
      "preflight", "global",    "single",      "protocol",
      "resources", "globaladmin", "concurrency", "runner"};
  auto pushSuite = [&](const std::string &name,
                       const std::array<int, 5> &counts) {
    rapidjson::Value s(rapidjson::kObjectType);
    AddStringMember(s, "suite", name, allocator);
    s.AddMember("total", counts[0], allocator);
    s.AddMember("passed", counts[1], allocator);
    s.AddMember("failed", counts[2], allocator);
    s.AddMember("unsupported", counts[3], allocator);
    s.AddMember("skipped", counts[4], allocator);
    suites.PushBack(s, allocator);
  };
  std::unordered_set<std::string> emittedSuites;
  for (const auto &name : suiteOrder) {
    auto it = suiteCounts.find(name);
    if (it != suiteCounts.end()) {
      pushSuite(name, it->second);
      emittedSuites.insert(name);
    }
  }
  for (const auto &[name, counts] : suiteCounts) {
    if (emittedSuites.find(name) == emittedSuites.end())
      pushSuite(name, counts);
  }

  rapidjson::Value findings(rapidjson::kObjectType);
  findings.AddMember("s1QueueMetricsExposed", queueMetricsPassed, allocator);
  findings.AddMember("s2CrossSessionIsolationPassed",
                     crossSessionIsolationPassed, allocator);
  findings.AddMember("s2SessionChurnPassed", sessionChurnPassed, allocator);
  findings.AddMember("s3SseStreamIsStub", protocolSseStub, allocator);
  findings.AddMember("s4PromptsLoggingLocked", promptsAndLoggingLocked,
                     allocator);
  findings.AddMember("s5BrowserCleanupConfirmGapRecorded",
                     browserCleanupConfirmGapRecorded, allocator);
  findings.AddMember("s6SingleHealthQueueMetricsGapRecorded",
                     singleHealthQueueMetricsGapRecorded, allocator);
  findings.AddMember("s7DefaultToolSurfacesExact16",
                     singleTools16 && globalTools16, allocator);

  doc.AddMember("singleEnvTools16", singleTools16, allocator);
  doc.AddMember("globalTools16", globalTools16, allocator);
  doc.AddMember("caseTotal", static_cast<int>(cases.size()), allocator);
  doc.AddMember("casePassed", passed, allocator);
  doc.AddMember("caseFailed", failed, allocator);
  doc.AddMember("caseUnsupported", unsupported, allocator);
  doc.AddMember("caseSkipped", skipped, allocator);
  doc.AddMember("sensitiveLeakCount", sensitiveLeaks, allocator);
  doc.AddMember("suites", suites, allocator);
  doc.AddMember("brosdkFindings", findings, allocator);
  doc.AddMember("unsupportedTools", unsupportedTools, allocator);
  doc.AddMember("cases", caseArray, allocator);
  doc.AddMember("failures", failures, allocator);
  return JsonToString(doc, true);
}

void FinalizeMcpRunResult(McpDeterministicRunResult &result,
                          const std::vector<McpCaseRecord> &cases,
                          std::uint16_t port) {
  result.finishedAt = wxui::WxStringToUtf8(wxDateTime::UNow().FormatISOCombined('T'));
  result.ok = std::all_of(cases.begin(), cases.end(), [](const auto &c) {
    return c.status == "passed" || c.status == "unsupported" ||
           c.status == "skipped";
  });
  result.reportJson = MakeMcpReportJson(result, cases, port);
  result.caseRows.clear();
  result.caseDetails.clear();
  for (const auto &c : cases) {
    result.caseRows.push_back(
        {c.status, c.suite, c.id, std::to_string(c.elapsedMs) + "ms",
         c.summary});
    std::ostringstream detail;
    detail << c.id << " / " << c.title << "\n";
    detail << "status: " << c.status << "\n";
    detail << "capabilityStatus: " << c.capabilityStatus << "\n";
    detail << "elapsedMs: " << c.elapsedMs << "\n\n";
    detail << "Assertions:\n";
    for (const auto &[name, ok] : c.assertions)
      detail << " - " << (ok ? "PASS " : "FAIL ") << name << "\n";
    if (!c.details.empty()) {
      detail << "\nDetails:\n";
      for (const auto &line : c.details)
        detail << " - " << line << "\n";
    }
    detail << "\nRequest:\n"
           << (c.requestPreview.empty() ? "(none)" : c.requestPreview)
           << "\n\nResponse:\n"
           << (c.responsePreview.empty() ? "(none)" : c.responsePreview)
           << "\n";
    result.caseDetails.push_back(detail.str());
  }
  const std::filesystem::path outDir = std::filesystem::current_path() / "out";
  std::filesystem::create_directories(outDir);
  const std::filesystem::path reportPath =
      outDir / "brostu-mcp-workbench-v2-report.json";
  std::ofstream report(reportPath, std::ios::binary);
  report << result.reportJson;
  result.reportPath = reportPath.generic_string();
  std::ostringstream summary;
  const int failed = static_cast<int>(std::count_if(
      cases.begin(), cases.end(), [](const auto &c) { return c.status == "failed"; }));
  const int unsupported = static_cast<int>(std::count_if(
      cases.begin(), cases.end(),
      [](const auto &c) { return c.status == "unsupported"; }));
  summary << (result.ok ? "PASS" : "FAIL") << " cases=" << cases.size()
          << " failed=" << failed << " unsupported=" << unsupported
          << " report=" << result.reportPath;
  result.summary = summary.str();
}

void RunGlobalSuiteCases(std::uint16_t port, const std::string &envId,
                         bool includeLifecycle,
                         std::vector<McpCaseRecord> &cases) {
  McpSession global;
  RunMcpCase(cases, "global.initialize", "global", "Global initialize",
             [&](McpCaseRecord &record) {
    global = InitializeMcpSession(port, record, "/sdk/v1/mcp");
    record.summary = "global MCP session initialized";
  });
  if (global.sessionId.empty())
    return;

  RunMcpCase(cases, "global.tools.list", "global", "Global tools/list",
             [&](McpCaseRecord &record) {
    rapidjson::Document doc = ListMcpTools(port, record, global);
    const auto names = ExtractToolNames(doc);
    AddCaseAssertion(record, "global.tools.exact_16",
                     ToolNameSetsEqual(names, McpGlobalToolNames()),
                     JoinToolNames(names));
    for (const char *singleTool : McpToolNames()) {
      AddCaseAssertion(record, std::string("global.no_single_tool.") + singleTool,
                       !ContainsToolName(McpGlobalToolNames(), singleTool),
                       singleTool);
    }
    std::string schemaError;
    AddCaseAssertion(record, "global.tools.schemas",
                     ToolsHaveObjectSchemas(doc, McpGlobalToolNames(),
                                            &schemaError, false),
                     schemaError);
    record.summary = "global tool surface is 16 tools";
  });

  RunMcpCase(cases, "global.health", "global", "sdk.health",
             [&](McpCaseRecord &record) {
    rapidjson::Document doc =
        CallMcpTool(port, record, global, "sdk.health", "{}");
    const auto *structured = McpStructuredContent(doc);
    std::uint64_t queueDepth = 0;
    std::uint64_t inflight = 0;
    AddCaseAssertion(record, "health.structured", structured != nullptr);
    AddCaseAssertion(record, "health.queueDepth",
                     McpHealthMetrics(structured, &queueDepth, &inflight));
    AddCaseAssertion(record, "health.inflight",
                     McpHealthMetrics(structured, &queueDepth, &inflight));
    record.summary = "queue/inflight metrics available";
  });

  RunMcpCase(cases, "global.env.list", "global", "env.list redaction",
             [&](McpCaseRecord &record) {
    rapidjson::Document doc = CallMcpTool(
        port, record, global, "env.list", R"({"page":1,"pageSize":10})");
    const auto *structured = McpStructuredContent(doc);
    AddCaseAssertion(record, "env_list.structured", structured != nullptr);
    AssertNoForbiddenPublicTokens(record, JsonToString(doc, false));
    record.summary = "env.list public response is redacted";
  });

  RunMcpCase(cases, "global.browser.status", "global",
             "browser.status redaction", [&](McpCaseRecord &record) {
    rapidjson::Document doc =
        CallMcpTool(port, record, global, "browser.status", "{}");
    const auto *structured = McpStructuredContent(doc);
    AddCaseAssertion(record, "status.structured", structured != nullptr);
    AssertNoForbiddenPublicTokens(record, JsonToString(doc, false));
    record.summary = "browser.status has no debug/raw handle leakage";
  });

  if (!envId.empty()) {
    RunMcpCase(cases, "global.env.resolve", "global", "env.resolve",
               [&](McpCaseRecord &record) {
      rapidjson::Document doc = CallMcpTool(
          port, record, global, "env.resolve",
          Format(R"({{"envId":"{}"}})", StringFromUtf8(envId)).Utf8());
      const auto *structured = McpStructuredContent(doc);
      AddCaseAssertion(record, "resolve.structured", structured != nullptr);
      AddCaseAssertion(record, "resolve.endpoint",
                       JsonToString(*structured, false).find(
                           "/sdk/v1/mcp/env/" + envId) != std::string::npos);
      record.summary = "canonical single-env endpoint returned";
    });

    RunMcpCase(cases, "global.mcp.endpoint", "global", "mcp.endpoint",
               [&](McpCaseRecord &record) {
      rapidjson::Document doc = CallMcpTool(
          port, record, global, "mcp.endpoint",
          Format(R"({{"envId":"{}"}})", StringFromUtf8(envId)).Utf8());
      const auto *structured = McpStructuredContent(doc);
      AddCaseAssertion(record, "endpoint.structured", structured != nullptr);
      AssertNoForbiddenPublicTokens(record, JsonToString(doc, false));
      rapidjson::Document rejected = CallMcpTool(
          port, record, global, "mcp.endpoint",
          Format(R"({{"envId":"{}","targetId":"forbidden"}})",
                 StringFromUtf8(envId))
              .Utf8(),
          true);
      ExpectToolError(record, rejected, "INVALID_PARAMS");
      record.summary = "endpoint returned and hidden arg rejected";
    });

    RunMcpCase(cases, "global.single-env-query-alias", "global",
               "single-env query alias", [&](McpCaseRecord &record) {
      McpSession alias = InitializeMcpSession(
          port, record, "/sdk/v1/mcp?envId=" + envId);
      rapidjson::Document doc = ListMcpTools(port, record, alias);
      const auto names = ExtractToolNames(doc);
      AddCaseAssertion(record, "alias.single_env_tools_16",
                       ToolNamesEqual(names, McpToolNames()),
                       JoinToolNames(names));
      CloseMcpSessionBestEffort(port, alias);
      record.summary = "?envId route preserved single-env MCP";
    });

    RunMcpCase(cases, "global.raw-request-boundaries", "global",
               "raw request boundaries", [&](McpCaseRecord &record) {
      rapidjson::Document nested = CallMcpTool(
          port, record, global, "browser.open",
          Format(R"({{"request":{{"metadata":{{"envId":"{}"}}}}}})",
                 StringFromUtf8(envId))
              .Utf8(),
          true);
      ExpectToolError(record, nested, "INVALID_PARAMS");
      rapidjson::Document legacy = CallMcpTool(
          port, record, global, "browser.open",
          Format(R"({{"request":{{"envIDList":["{}"]}}}})",
                 StringFromUtf8(envId))
              .Utf8(),
          true);
      ExpectToolError(record, legacy, "INVALID_PARAMS");
      rapidjson::Document mixed = CallMcpTool(
          port, record, global, "browser.open",
          Format(R"({{"request":{{"envs":[{{"envId":"{}"}}],"envIds":["{}"]}}}})",
                 StringFromUtf8(envId), StringFromUtf8(envId))
              .Utf8(),
          true);
      ExpectToolError(record, mixed, "INVALID_PARAMS");
      record.summary = "nested, legacy, and mixed alias requests rejected";
    });
  }

  if (includeLifecycle && !envId.empty()) {
    std::string openTaskId;
    RunMcpCase(cases, "global.browser.open-alias", "global",
               "browser.open request.envIds",
               [&](McpCaseRecord &record) {
      rapidjson::Document doc = CallMcpTool(
          port, record, global, "browser.open",
          Format(R"({{"request":{{"envIds":["{}"]}}}})",
                 StringFromUtf8(envId))
              .Utf8());
      const auto *structured = McpStructuredContent(doc);
      AddCaseAssertion(record, "open.structured", structured != nullptr);
      openTaskId = structured ? JsonStringMember(*structured, "taskId") : "";
      AddCaseAssertion(record, "open.taskId", !openTaskId.empty());
      AddCaseAssertion(record, "open.sdkReqId",
                       structured && structured->HasMember("sdkReqId") &&
                           (*structured)["sdkReqId"].IsUint64() &&
                           (*structured)["sdkReqId"].GetUint64() > 0);
      record.summary = "open accepted with request.envIds";
    });

    if (!openTaskId.empty()) {
      RunMcpCase(cases, "global.task.get-open", "global",
                 "task.get open terminal", [&](McpCaseRecord &record) {
        for (int i = 0; i < 60; ++i) {
          rapidjson::Document doc = CallMcpTool(
              port, record, global, "task.get",
              Format(R"({{"taskId":"{}"}})", StringFromUtf8(openTaskId)).Utf8());
          const auto *structured = McpStructuredContent(doc);
          const std::string status =
              structured ? JsonStringMember(*structured, "status") : "";
          if (status == "succeeded") {
            record.summary = "open task succeeded";
            return;
          }
          if (status == "failed")
            throw std::runtime_error("open task failed");
          std::this_thread::sleep_for(std::chrono::milliseconds(500));
        }
        throw std::runtime_error("open task did not reach terminal state");
      });
    }

    std::string closeTaskId;
    RunMcpCase(cases, "global.browser.close-alias", "global",
               "browser.close request.envList",
               [&](McpCaseRecord &record) {
      rapidjson::Document doc = CallMcpTool(
          port, record, global, "browser.close",
          Format(R"({{"request":{{"envList":[{{"envId":"{}"}}]}}}})",
                 StringFromUtf8(envId))
              .Utf8());
      const auto *structured = McpStructuredContent(doc);
      AddCaseAssertion(record, "close.structured", structured != nullptr);
      closeTaskId = structured ? JsonStringMember(*structured, "taskId") : "";
      AddCaseAssertion(record, "close.taskId", !closeTaskId.empty());
      AddCaseAssertion(record, "close.sdkReqId",
                       structured && structured->HasMember("sdkReqId") &&
                           (*structured)["sdkReqId"].IsUint64() &&
                           (*structured)["sdkReqId"].GetUint64() > 0);
      record.summary = "close accepted with request.envList";
    });

    if (!closeTaskId.empty()) {
      RunMcpCase(cases, "global.task.get-close", "global",
                 "task.get close terminal", [&](McpCaseRecord &record) {
        for (int i = 0; i < 60; ++i) {
          rapidjson::Document doc = CallMcpTool(
              port, record, global, "task.get",
              Format(R"({{"taskId":"{}"}})", StringFromUtf8(closeTaskId)).Utf8());
          const auto *structured = McpStructuredContent(doc);
          const std::string status =
              structured ? JsonStringMember(*structured, "status") : "";
          if (status == "succeeded") {
            record.summary = "close task succeeded";
            return;
          }
          if (status == "failed")
            throw std::runtime_error("close task failed");
          std::this_thread::sleep_for(std::chrono::milliseconds(500));
        }
        throw std::runtime_error("close task did not reach terminal state");
      });
    }
  }

  RunMcpCase(cases, "global.final-health", "global", "final sdk.health",
             [&](McpCaseRecord &record) {
    rapidjson::Document doc =
        CallMcpTool(port, record, global, "sdk.health", "{}");
    const auto *structured = McpStructuredContent(doc);
    std::uint64_t queueDepth = 0;
    std::uint64_t inflight = 0;
    AddCaseAssertion(record, "final_health.structured", structured != nullptr);
    AddCaseAssertion(record, "queueDepth.zero",
                     McpHealthMetrics(structured, &queueDepth, &inflight) &&
                         queueDepth == 0);
    AddCaseAssertion(record, "inflight.zero",
                     McpHealthMetrics(structured, &queueDepth, &inflight) &&
                         inflight == 0);
    record.summary = "global queue/inflight returned to zero";
  });

  CloseMcpSessionBestEffort(port, global);
}

void RunProtocolSuiteCases(std::uint16_t port, const std::string &envId,
                           std::vector<McpCaseRecord> &cases) {
  if (envId.empty())
    return;
  const std::string path = "/sdk/v1/mcp/env/" + envId;
  McpSession session;
  RunMcpCase(cases, "protocol.initialize", "protocol",
             "protocol suite initialize", [&](McpCaseRecord &record) {
    session = InitializeMcpSession(port, record, path);
    record.summary = "single-env protocol session initialized";
  });
  if (session.sessionId.empty())
    return;

  RunMcpCase(cases, "protocol.ping", "protocol", "JSON-RPC ping",
             [&](McpCaseRecord &record) {
    McpHttpResult response =
        RunMcpRequest(port, record, "POST", path,
                      BuildMcpJsonRpcJson("ping", "{}", 11),
                      session.sessionId, session.protocolVersion);
    rapidjson::Document doc = ParseMcpEnvelope(record, response);
    AddCaseAssertion(record, "ping.result",
                     doc.HasMember("result") && doc["result"].IsObject());
    AddCaseAssertion(record, "ping.id", doc.HasMember("id") &&
                                        doc["id"].IsInt() &&
                                        doc["id"].GetInt() == 11);
    record.summary = "ping returned empty result";
  });

  RunMcpCase(cases, "protocol.initialized-notify", "protocol",
             "notifications/initialized", [&](McpCaseRecord &record) {
    McpHttpResult noId = RunMcpRequest(
        port, record, "POST", path,
        BuildMcpJsonRpcJson("notifications/initialized", "{}", 12, false),
        session.sessionId, session.protocolVersion);
    AddCaseAssertion(record, "notify.no_id.http_202", noId.status == 202,
                     std::to_string(noId.status));
    AddCaseAssertion(record, "notify.no_id.empty_body", noId.body.empty(),
                     noId.body);
    McpHttpResult withId = RunMcpRequest(
        port, record, "POST", path,
        BuildMcpJsonRpcJson("notifications/initialized", "{}", 13),
        session.sessionId, session.protocolVersion);
    rapidjson::Document doc = ParseMcpEnvelope(record, withId);
    AddCaseAssertion(record, "notify.with_id.result",
                     doc.HasMember("result") && doc["result"].IsObject());
    record.summary = "notification behavior locked";
  });

  RunMcpCase(cases, "protocol.prompts-list", "protocol",
             "prompts/list is empty", [&](McpCaseRecord &record) {
    McpHttpResult response =
        RunMcpRequest(port, record, "POST", path,
                      BuildMcpJsonRpcJson("prompts/list", "{}", 14),
                      session.sessionId, session.protocolVersion);
    rapidjson::Document doc = ParseMcpEnvelope(record, response);
    AddCaseAssertion(record, "prompts.empty",
                     doc["result"].IsObject() &&
                         doc["result"].HasMember("prompts") &&
                         doc["result"]["prompts"].IsArray() &&
                         doc["result"]["prompts"].Empty());
    record.summary = "prompts/list currently returns empty list";
  });

  RunMcpCase(cases, "protocol.logging-set-level", "protocol",
             "logging/setLevel no-op", [&](McpCaseRecord &record) {
    McpHttpResult response = RunMcpRequest(
        port, record, "POST", path,
        BuildMcpJsonRpcJson("logging/setLevel", R"({"level":"debug"})", 15),
        session.sessionId, session.protocolVersion);
    rapidjson::Document doc = ParseMcpEnvelope(record, response);
    AddCaseAssertion(record, "logging.result",
                     doc.HasMember("result") && doc["result"].IsObject());
    record.summary = "logging/setLevel result is stable empty object";
  });

  RunMcpCase(cases, "protocol.unknown-method", "protocol",
             "unknown method", [&](McpCaseRecord &record) {
    McpHttpResult response = RunMcpRequest(
        port, record, "POST", path,
        BuildMcpJsonRpcJson("brostu/unknown", "{}", 16), session.sessionId,
        session.protocolVersion);
    ExpectJsonRpcError(record, response, -32601);
    record.summary = "unknown method returned -32601";
  });

  RunMcpCase(cases, "protocol.invalid-json", "protocol", "invalid JSON body",
             [&](McpCaseRecord &record) {
    McpHttpResult response =
        RunMcpRequest(port, record, "POST", path, "{invalid-json",
                      session.sessionId, session.protocolVersion);
    ExpectJsonRpcError(record, response, -32700);
    record.summary = "parse error returned -32700";
  });

  RunMcpCase(cases, "protocol.body-too-large", "protocol",
             "request body limit", [&](McpCaseRecord &record) {
    std::string body(1024 * 1024 + 64, 'x');
    McpHttpResult response =
        RunMcpRequest(port, record, "POST", path, body, session.sessionId,
                      session.protocolVersion);
    AddCaseAssertion(record, "too_large.http_400", response.status == 400,
                     std::to_string(response.status));
    AddCaseAssertion(record, "too_large.message",
                     response.body.find("request body is too large") !=
                         std::string::npos,
                     response.body);
    record.summary = "1MiB control-plane limit enforced";
  });

  RunMcpCase(cases, "protocol.missing-session", "protocol",
             "missing session", [&](McpCaseRecord &record) {
    McpHttpResult response =
        RunMcpRequest(port, record, "POST", path, BuildMcpToolsListJson(), {});
    AddCaseAssertion(record, "missing_session.http_401",
                     response.status == 401, std::to_string(response.status));
    ExpectJsonRpcError(record, response, -32001);
    record.summary = "tools/list without session rejected";
  });

  RunMcpCase(cases, "protocol.stale-session-initialize", "protocol",
             "initialize rejects stale session", [&](McpCaseRecord &record) {
    const std::string stale = session.sessionId;
    const std::string staleProtocol = session.protocolVersion;
    McpHttpResult closed = RunMcpRequest(port, record, "DELETE", path, {},
                                         stale, staleProtocol);
    AddCaseAssertion(record, "delete.http_204", closed.status == 204,
                     std::to_string(closed.status));
    McpHttpResult init =
        RunMcpRequest(port, record, "POST", path, BuildMcpInitializeJson(),
                      stale, staleProtocol);
    AddCaseAssertion(record, "stale_initialize.rejected",
                     init.status == 404 || init.status == 409,
                     std::to_string(init.status));
    AddCaseAssertion(record, "stale_initialize.no_session",
                     init.sessionId.empty(), init.sessionId);
    session = InitializeMcpSession(port, record, path);
    AddCaseAssertion(record, "replacement_session.active",
                     !session.sessionId.empty() && session.sessionId != stale);
    record.summary = "stale initialize rejected; fresh handshake completed";
  });

  RunMcpCase(cases, "protocol.http-method-matrix", "protocol",
             "HTTP method matrix", [&](McpCaseRecord &record) {
    McpHttpResult options =
        RunMcpRequest(port, record, "OPTIONS", path, {}, {});
    AddCaseAssertion(record, "options.204", options.status == 204,
                     std::to_string(options.status));
    McpHttpResult put =
        RunMcpRequest(port, record, "PUT", path, "{}", session.sessionId,
                      session.protocolVersion);
    AddCaseAssertion(record, "put.405", put.status == 405,
                     std::to_string(put.status));
    AddCaseAssertion(record, "put.allow",
                     HeaderValue(put, "Allow").find("POST") !=
                         std::string::npos,
                     HeaderValue(put, "Allow"));
    McpHttpResult missing = RunMcpRequest(
        port, record, "POST", path + "/missing", "{}", session.sessionId,
        session.protocolVersion);
    AddCaseAssertion(record, "post_suffix.404", missing.status == 404,
                     std::to_string(missing.status));
    record.summary = "OPTIONS/PUT/POST suffix semantics locked";
  });

  RunMcpCase(cases, "protocol.sse-stream-stub", "protocol",
             "GET stream stub", [&](McpCaseRecord &record) {
    McpHttpResult stream =
        RunMcpRequest(port, record, "GET", path, {}, session.sessionId,
                      session.protocolVersion);
    AddCaseAssertion(record, "stream.http_200", stream.status == 200,
                     std::to_string(stream.status));
    AddCaseAssertion(record, "stream.content_type",
                     HeaderValue(stream, "Content-Type").find(
                         "text/event-stream") != std::string::npos,
                     HeaderValue(stream, "Content-Type"));
    AddCaseAssertion(record, "stream.ready",
                     stream.body.find("stream ready") != std::string::npos,
                     stream.body);
    record.summary = "SSE endpoint is current stub";
  });

  RunMcpCase(cases, "protocol.global-health-http", "protocol",
             "global health HTTP", [&](McpCaseRecord &record) {
    McpHttpResult health =
        RunMcpRequest(port, record, "GET", "/sdk/v1/mcp/health", {}, {});
    AddCaseAssertion(record, "health.http_200", health.status == 200,
                     std::to_string(health.status));
    rapidjson::Document doc;
    AddCaseAssertion(record, "health.json",
                     ParseJsonDocument(health.body, doc) && doc.IsObject());
    AddCaseAssertion(record, "health.scope",
                     JsonStringMember(doc, "scope") == "global",
                     health.body);
    AddCaseAssertion(record, "health.queue",
                     doc.HasMember("queueDepth") &&
                         doc.HasMember("inflightToolCalls"));
    AddCaseAssertion(record, "health.tools_16",
                     doc.HasMember("toolCount") && doc["toolCount"].IsInt() &&
                         doc["toolCount"].GetInt() == 16,
                     health.body);
    record.summary = "global health exposes queue metrics";
  });

  RunMcpCase(cases, "protocol.single-health-http", "protocol",
             "single health HTTP", [&](McpCaseRecord &record) {
    McpHttpResult health =
        RunMcpRequest(port, record, "GET", path + "/health", {}, {});
    AddCaseAssertion(record, "health.http_200", health.status == 200,
                     std::to_string(health.status));
    rapidjson::Document doc;
    AddCaseAssertion(record, "health.json",
                     ParseJsonDocument(health.body, doc) && doc.IsObject());
    AddCaseAssertion(record, "health.server",
                     JsonStringMember(doc, "server") == "brosdk-mcp");
    AddCaseAssertion(record, "health.envId",
                     JsonStringMember(doc, "envId") == envId);
    AddCaseAssertion(record, "health.tools_16",
                     doc.HasMember("toolCount") && doc["toolCount"].IsInt() &&
                         doc["toolCount"].GetInt() == 16,
                     health.body);
    AddCaseAssertion(record, "health.no_queue_depth",
                     !doc.HasMember("queueDepth"));
    record.summary = "single health currently has no queue metrics";
  });

  CloseMcpSessionBestEffort(port, session);
}

void RunResourcesSuiteCases(std::uint16_t port, const std::string &envId,
                            const McpFixturePaths &fixture,
                            std::vector<McpCaseRecord> &cases) {
  if (envId.empty())
    return;
  const std::string path = "/sdk/v1/mcp/env/" + envId;
  McpSession session;
  int page = 1;
  McpArtifactInfo artifact;

  RunMcpCase(cases, "resources.initialize", "resources",
             "resources suite initialize", [&](McpCaseRecord &record) {
    session = InitializeMcpSession(port, record, path);
    record.summary = "resources MCP session initialized";
  });
  if (session.sessionId.empty())
    return;

  RunMcpCase(cases, "resources.list-baseline", "resources",
             "resources/list baseline", [&](McpCaseRecord &record) {
    McpHttpResult response =
        RunMcpRequest(port, record, "POST", path,
                      BuildMcpJsonRpcJson("resources/list", "{}", 31),
                      session.sessionId, session.protocolVersion);
    rapidjson::Document doc = ParseMcpEnvelope(record, response);
    AddCaseAssertion(record, "resources.array",
                     doc["result"].IsObject() &&
                         doc["result"].HasMember("resources") &&
                         doc["result"]["resources"].IsArray());
    AssertNoForbiddenPublicTokens(record, JsonToString(doc, false));
    record.summary = "resources/list returned a valid resource array";
  });

  RunMcpCase(cases, "resources.prepare-page", "resources",
             "navigate fixture for artifacts", [&](McpCaseRecord &record) {
    McpSession &s = session;
    rapidjson::Document active =
        CallMcpTool(port, record, s, "tabs", R"({"action":"current"})");
    const auto *structured = McpStructuredContent(active);
    int detectedPage = 0;
    if (structured)
      JsonFindPositiveIntByKey(*structured, {"page", "pageId"}, &detectedPage);
    if (detectedPage <= 0) {
      rapidjson::Document created = CallMcpTool(
          port, record, s, "tabs",
          Format(R"({{"action":"new","url":"{}"}})",
                 StringFromUtf8(fixture.url))
              .Utf8());
      structured = McpStructuredContent(created);
      if (structured)
        JsonFindPositiveIntByKey(*structured, {"page", "pageId"}, &detectedPage);
    }
    AddCaseAssertion(record, "tabs.page", detectedPage > 0);
    page = detectedPage;
    CallMcpTool(port, record, s, "navigate",
                Format(R"({{"page":{},"action":"url","url":"{}"}})", page,
                       StringFromUtf8(fixture.url))
                    .Utf8());
    CallMcpTool(port, record, s, "wait",
                Format(R"({{"page":{},"for":"selector","value":"#product-search","timeout":15000}})",
                       page)
                    .Utf8());
    record.summary = "fixture page ready";
  });

  RunMcpCase(cases, "resources.artifact-roundtrip", "resources",
             "artifact via screenshot/pdf + resources/read",
             [&](McpCaseRecord &record) {
    rapidjson::Document screenshot = CallMcpTool(
        port, record, session, "screenshot",
        Format(R"({{"page":{},"format":"png","fullPage":true}})", page).Utf8(),
        true);
    if (!ExtractArtifactInfo(screenshot, artifact)) {
      rapidjson::Document pdf = CallMcpTool(
          port, record, session, "pdf",
          Format(R"({{"page":{},"printBackground":true}})", page).Utf8(),
          true);
      ExtractArtifactInfo(pdf, artifact);
    }
    if (artifact.artifactId.empty()) {
      record.status = "unsupported";
      record.capabilityStatus = "unsupported";
      record.summary = "screenshot/pdf returned inline content, no artifact";
      return;
    }
    McpHttpResult listResponse =
        RunMcpRequest(port, record, "POST", path,
                      BuildMcpJsonRpcJson("resources/list", "{}", 32),
                      session.sessionId, session.protocolVersion);
    rapidjson::Document listDoc = ParseMcpEnvelope(record, listResponse);
    const auto uris = ExtractResourceUris(listDoc);
    AddCaseAssertion(record, "artifact.in_resources",
                     std::find(uris.begin(), uris.end(), artifact.uri) !=
                         uris.end(),
                     artifact.uri);
    McpHttpResult readResponse = RunMcpRequest(
        port, record, "POST", path,
        BuildMcpJsonRpcJson(
            "resources/read",
            Format(R"({{"uri":"{}","offset":0,"limit":65536}})",
                   StringFromUtf8(artifact.uri))
                .Utf8(),
            33),
        session.sessionId, session.protocolVersion);
    rapidjson::Document readDoc = ParseMcpEnvelope(record, readResponse);
    AddCaseAssertion(record, "resource.blob",
                     !FirstResourceBlob(readDoc).empty(),
                     "resources/read did not return blob content");
    AssertNoForbiddenPublicTokens(record, JsonToString(readDoc, false));
    record.summary = "artifact visible through resources/read";
  });

  RunMcpCase(cases, "resources.chunk-read-hash", "resources",
             "artifact HTTP chunk hash", [&](McpCaseRecord &record) {
    if (artifact.artifactId.empty()) {
      record.status = "unsupported";
      record.capabilityStatus = "unsupported";
      record.summary = "no artifact from previous case";
      return;
    }
    std::string bytes;
    std::string actualSha;
    std::string error;
    AddCaseAssertion(record, "artifact.http_read",
                     ReadArtifactByHttp(port, session, artifact, bytes,
                                        actualSha, &error),
                     error);
    if (artifact.size > 0) {
      AddCaseAssertion(record, "artifact.size",
                       bytes.size() == static_cast<std::size_t>(artifact.size),
                       "expected " + std::to_string(artifact.size) +
                           ", got " + std::to_string(bytes.size()));
    }
    if (!artifact.sha256.empty()) {
      AddCaseAssertion(record, "artifact.sha256",
                       ToLowerAscii(actualSha) == ToLowerAscii(artifact.sha256),
                       actualSha);
    }
    McpHttpResult outOfRange = RunMcpRequest(
        port, record, "GET",
        session.path + "/artifacts/" + artifact.artifactId +
            "?offset=999999999999&limit=1",
        {}, session.sessionId, session.protocolVersion);
    AddCaseAssertion(record, "artifact.out_of_range_rejected",
                     outOfRange.status >= 400, std::to_string(outOfRange.status));
    record.summary = "artifact chunk read hash checked";
  });

  RunMcpCase(cases, "resources.cross-session-forbidden", "resources",
             "artifact cross-session isolation", [&](McpCaseRecord &record) {
    if (artifact.artifactId.empty()) {
      record.status = "unsupported";
      record.capabilityStatus = "unsupported";
      record.summary = "no artifact to isolate";
      return;
    }
    McpSession second = InitializeMcpSession(port, record, path);
    McpHttpResult forbidden = RunMcpRequest(
        port, record, "GET",
        session.path + "/artifacts/" + artifact.artifactId +
            "?offset=0&limit=64",
        {}, second.sessionId, second.protocolVersion);
    AddCaseAssertion(record, "cross_session.denied",
                     forbidden.status == 403 || forbidden.status == 404,
                     std::to_string(forbidden.status));
    CloseMcpSessionBestEffort(port, second);
    record.summary = "artifact cannot cross MCP sessions";
  });

  RunMcpCase(cases, "resources.cleanup-on-close", "resources",
             "artifact cleanup after session close", [&](McpCaseRecord &record) {
    if (artifact.artifactId.empty()) {
      record.status = "unsupported";
      record.capabilityStatus = "unsupported";
      record.summary = "no artifact to cleanup";
      return;
    }
    McpHttpResult closed =
        RunMcpRequest(port, record, "DELETE", session.path, {},
                      session.sessionId, session.protocolVersion);
    AddCaseAssertion(record, "delete.http_204", closed.status == 204,
                     std::to_string(closed.status));
    McpHttpResult gone = RunMcpRequest(
        port, record, "GET",
        session.path + "/artifacts/" + artifact.artifactId +
            "?offset=0&limit=64",
        {}, session.sessionId, session.protocolVersion);
    AddCaseAssertion(record, "artifact.gone",
                     gone.status == 404 || gone.status == 403,
                     std::to_string(gone.status));
    session.sessionId.clear();
    record.summary = "session cleanup removed artifact access";
  });

  CloseMcpSessionBestEffort(port, session);
}

void RunConcurrencySuiteCases(std::uint16_t port, const std::string &envId,
                              const McpFixturePaths &fixture,
                              std::vector<McpCaseRecord> &cases) {
  if (envId.empty())
    return;
  const std::string path = "/sdk/v1/mcp/env/" + envId;
  McpSession session;
  int page = 1;

  RunMcpCase(cases, "concurrency.prepare", "concurrency",
             "prepare fixture session", [&](McpCaseRecord &record) {
    session = InitializeMcpSession(port, record, path);
    rapidjson::Document active =
        CallMcpTool(port, record, session, "tabs", R"({"action":"current"})");
    const auto *structured = McpStructuredContent(active);
    int detectedPage = 0;
    if (structured)
      JsonFindPositiveIntByKey(*structured, {"page", "pageId"}, &detectedPage);
    if (detectedPage <= 0) {
      rapidjson::Document created = CallMcpTool(
          port, record, session, "tabs",
          Format(R"({{"action":"new","url":"{}"}})",
                 StringFromUtf8(fixture.url))
              .Utf8());
      structured = McpStructuredContent(created);
      if (structured)
        JsonFindPositiveIntByKey(*structured, {"page", "pageId"}, &detectedPage);
    }
    AddCaseAssertion(record, "tabs.page", detectedPage > 0);
    page = detectedPage;
    CallMcpTool(port, record, session, "navigate",
                Format(R"({{"page":{},"action":"url","url":"{}"}})", page,
                       StringFromUtf8(fixture.url))
                    .Utf8());
    CallMcpTool(port, record, session, "wait",
                Format(R"({{"page":{},"for":"selector","value":"#product-search","timeout":15000}})",
                       page)
                    .Utf8());
    record.summary = "fixture ready for bounded concurrency";
  });

  RunMcpCase(cases, "concurrency.parallel-reads", "concurrency",
             "parallel read/grep", [&](McpCaseRecord &record) {
    struct WorkerResult {
      bool ok = false;
      int status = 0;
      std::string body;
      std::string error;
    };
    std::mutex mutex;
    std::vector<WorkerResult> results(6);
    std::vector<std::thread> workers;
    for (int i = 0; i < 6; ++i) {
      workers.emplace_back([&, i] {
        const std::string body =
            i % 2 == 0
                ? BuildToolCallBody(
                      "read",
                      Format(R"({{"page":{},"format":"markdown","includeLinks":true}})",
                             page)
                          .Utf8(),
                      100 + i)
                : BuildToolCallBody(
                      "grep",
                      Format(R"({{"page":{},"pattern":"OrbitBridge","limit":10}})",
                             page)
                          .Utf8(),
                      100 + i);
        McpHttpResult http =
            SendMcpHttp(port, "POST", session.path, body, session.sessionId,
                        session.protocolVersion);
        WorkerResult wr;
        wr.ok = http.ok;
        wr.status = http.status;
        wr.body = http.body;
        wr.error = http.error;
        std::lock_guard<std::mutex> lock(mutex);
        results[static_cast<std::size_t>(i)] = std::move(wr);
      });
    }
    for (auto &worker : workers)
      worker.join();
    for (std::size_t i = 0; i < results.size(); ++i) {
      AddCaseAssertion(record, "parallel." + std::to_string(i) + ".http_2xx",
                       results[i].status >= 200 && results[i].status < 300,
                       results[i].error.empty()
                           ? std::to_string(results[i].status)
                           : results[i].error);
      rapidjson::Document doc;
      AddCaseAssertion(record,
                       "parallel." + std::to_string(i) + ".json",
                       ParseJsonDocument(results[i].body, doc) &&
                           doc.IsObject() && doc.HasMember("result"));
      AddCaseAssertion(record,
                       "parallel." + std::to_string(i) + ".no_tool_error",
                       !McpResultIsToolError(doc), results[i].body);
    }
    record.summary = "six bounded read/grep calls succeeded";
  });

  RunMcpCase(cases, "concurrency.queue-metrics", "concurrency",
             "queue metrics return to zero", [&](McpCaseRecord &record) {
    McpSession global = InitializeMcpSession(port, record, "/sdk/v1/mcp");
    rapidjson::Document doc =
        CallMcpTool(port, record, global, "sdk.health", "{}");
    const auto *structured = McpStructuredContent(doc);
    std::uint64_t queueDepth = 0;
    std::uint64_t inflight = 0;
    AddCaseAssertion(record, "sdk_health.structured", structured != nullptr);
    AddCaseAssertion(record, "sdk_health.queue_zero",
                     McpHealthMetrics(structured, &queueDepth, &inflight) &&
                         queueDepth == 0);
    AddCaseAssertion(record, "sdk_health.inflight_zero",
                     McpHealthMetrics(structured, &queueDepth, &inflight) &&
                         inflight == 0);
    McpHttpResult health =
        RunMcpRequest(port, record, "GET", "/sdk/v1/mcp/health", {}, {});
    rapidjson::Document healthDoc;
    AddCaseAssertion(record, "http_health.json",
                     ParseJsonDocument(health.body, healthDoc) &&
                         healthDoc.IsObject());
    AddCaseAssertion(record, "http_health.queue_zero",
                     healthDoc.HasMember("queueDepth") &&
                         healthDoc["queueDepth"].IsInt() &&
                         healthDoc["queueDepth"].GetInt() == 0);
    AddCaseAssertion(record, "http_health.inflight_zero",
                     healthDoc.HasMember("inflightToolCalls") &&
                         healthDoc["inflightToolCalls"].IsInt() &&
                         healthDoc["inflightToolCalls"].GetInt() == 0);
    CloseMcpSessionBestEffort(port, global);
    record.summary = "global queue and inflight metrics are zero";
  });

  RunMcpCase(cases, "concurrency.session-churn", "concurrency",
             "session churn", [&](McpCaseRecord &record) {
    std::unordered_set<std::string> ids;
    for (int i = 0; i < 8; ++i) {
      McpSession churn = InitializeMcpSession(port, record, path);
      AddCaseAssertion(record, "churn.session." + std::to_string(i),
                       !churn.sessionId.empty());
      AddCaseAssertion(record, "churn.unique." + std::to_string(i),
                       ids.insert(churn.sessionId).second);
      McpHttpResult closed =
          RunMcpRequest(port, record, "DELETE", churn.path, {},
                        churn.sessionId, churn.protocolVersion);
      AddCaseAssertion(record, "churn.delete." + std::to_string(i),
                       closed.status == 204, std::to_string(closed.status));
    }
    McpSession final = InitializeMcpSession(port, record, path);
    rapidjson::Document tools = ListMcpTools(port, record, final);
    AddCaseAssertion(record, "churn.final_tools",
                     ToolNamesEqual(ExtractToolNames(tools), McpToolNames()));
    CloseMcpSessionBestEffort(port, final);
    record.summary = "session churn completed with stable endpoint";
  });

  CloseMcpSessionBestEffort(port, session);
}

std::string BuildBrotuMcpAdminCreateRequest(const std::string &name) {
  rapidjson::Document request(rapidjson::kObjectType);
  auto &alloc = request.GetAllocator();
  AddStringMember(request, "topic", "proxy", alloc);
  AddStringMember(request, "envName", name, alloc);
  AddStringMember(request, "remark", "brostu-mcp-admin-crud", alloc);
  AddStringMember(request, "customerId", "brostu-mcp-admin", alloc);
  AddStringMember(request, "proxy", "", alloc);
  AddStringMember(request, "bridgeProxy", "", alloc);
  rapidjson::Value finger(rapidjson::kObjectType);
  AddStringMember(finger, "system", "Windows 10", alloc);
  AddStringMember(finger, "kernel", "Chrome", alloc);
  AddStringMember(finger, "kernelVersion", "134", alloc);
  AddStringMember(finger, "uaVersion", "134", alloc);
  rapidjson::Value languages(rapidjson::kArrayType);
  languages.PushBack(rapidjson::Value("zh-CN", alloc), alloc);
  finger.AddMember("language", languages, alloc);
  request.AddMember("finger", finger, alloc);

  rapidjson::Document wrapper(rapidjson::kObjectType);
  auto &wrapperAlloc = wrapper.GetAllocator();
  rapidjson::Value copied;
  copied.CopyFrom(request, wrapperAlloc);
  wrapper.AddMember("request", copied, wrapperAlloc);
  return JsonToString(wrapper, true);
}

std::string BuildBrotuMcpAdminUpdateRequest(const std::string &envId,
                                            const std::string &name) {
  rapidjson::Document request(rapidjson::kObjectType);
  auto &alloc = request.GetAllocator();
  AddStringMember(request, "envId", envId, alloc);
  AddStringMember(request, "envName", name, alloc);
  AddStringMember(request, "remark", "brostu-mcp-admin-crud-updated", alloc);
  rapidjson::Document wrapper(rapidjson::kObjectType);
  auto &wrapperAlloc = wrapper.GetAllocator();
  rapidjson::Value copied;
  copied.CopyFrom(request, wrapperAlloc);
  wrapper.AddMember("request", copied, wrapperAlloc);
  return JsonToString(wrapper, true);
}

void DestroyAdminEnvBestEffort(std::uint16_t port, const McpSession &global,
                               const std::string &envId) {
  if (!IsSafeEnvId(envId))
    return;
  SendMcpHttp(port, "POST", global.path,
              BuildToolCallBody(
                  "env.destroy",
                  Format(R"({{"envId":"{}","confirmDestroy":true}})",
                         StringFromUtf8(envId))
                      .Utf8()),
              global.sessionId, global.protocolVersion);
}

void RunGlobalAdminSuiteCases(std::uint16_t port,
                              std::vector<McpCaseRecord> &cases) {
  McpSession global;
  std::string createdEnvId;
  const std::string adminName =
      "brostu-mcp-admin-" +
      std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(
                         std::chrono::system_clock::now().time_since_epoch())
                         .count());

  RunMcpCase(cases, "globaladmin.initialize", "globaladmin",
             "global admin initialize", [&](McpCaseRecord &record) {
    global = InitializeMcpSession(port, record, "/sdk/v1/mcp");
    record.summary = "global MCP session initialized for admin CRUD";
  });
  if (global.sessionId.empty())
    return;

  RunMcpCase(cases, "globaladmin.sdk-info", "globaladmin",
             "sdk.info redaction", [&](McpCaseRecord &record) {
    rapidjson::Document doc = CallMcpTool(port, record, global, "sdk.info", "{}");
    AssertNoForbiddenPublicTokens(record, JsonToString(doc, false));
    AddCaseAssertion(record, "sdk_info.result", doc.HasMember("result"));
    record.summary = "sdk.info is callable and redacted";
  });

  RunMcpCase(cases, "globaladmin.env-create-get-update", "globaladmin",
             "env create/get/update", [&](McpCaseRecord &record) {
    rapidjson::Document created = CallMcpTool(
        port, record, global, "env.create",
        BuildBrotuMcpAdminCreateRequest(adminName), true);
    std::string code;
    std::string message;
    if (McpResultIsToolError(created, &code, &message)) {
      record.details.push_back("backend message: " + message);
      if (IsGlobalAdminOptionalToolError(code)) {
        record.status = "unsupported";
        record.capabilityStatus = "unsupported";
        record.summary = "env.create unsupported or denied: " + code;
        return;
      }
      AddCaseAssertion(record, "env.create.no_unexpected_error", false,
                       code + " " + message);
      return;
    }
    AssertNoForbiddenPublicTokens(record, JsonToString(created, false));
    AddCaseAssertion(record, "created.envId",
                     JsonFindStringByKey(created, "envId", &createdEnvId) &&
                         IsSafeEnvId(createdEnvId),
                     "envId not found in create response");
    rapidjson::Document got = CallMcpTool(
        port, record, global, "env.get",
        Format(R"({{"envId":"{}"}})", StringFromUtf8(createdEnvId)).Utf8());
    AssertNoForbiddenPublicTokens(record, JsonToString(got, false));
    rapidjson::Document updated = CallMcpTool(
        port, record, global, "env.update",
        BuildBrotuMcpAdminUpdateRequest(createdEnvId, adminName + "-updated"),
        true);
    if (McpResultIsToolError(updated, &code, &message)) {
      record.details.push_back("backend message: " + message);
      if (IsGlobalAdminOptionalToolError(code)) {
        record.status = "unsupported";
        record.capabilityStatus = "unsupported";
        record.summary = "env.update unsupported or denied: " + code;
        return;
      }
      AddCaseAssertion(record, "env.update.no_unexpected_error", false,
                       code + " " + message);
      return;
    }
    AssertNoForbiddenPublicTokens(record, JsonToString(updated, false));
    record.summary = "admin test environment created and updated";
  });

  RunMcpCase(cases, "globaladmin.env-destroy-requires-confirm", "globaladmin",
             "env.destroy requires confirm", [&](McpCaseRecord &record) {
    if (createdEnvId.empty()) {
      record.status = "unsupported";
      record.capabilityStatus = "unsupported";
      record.summary = "no created admin env";
      return;
    }
    rapidjson::Document rejected = CallMcpTool(
        port, record, global, "env.destroy",
        Format(R"({{"envId":"{}"}})", StringFromUtf8(createdEnvId)).Utf8(),
        true);
    ExpectToolError(record, rejected, "FORBIDDEN");
    rapidjson::Document stillExists = CallMcpTool(
        port, record, global, "env.get",
        Format(R"({{"envId":"{}"}})", StringFromUtf8(createdEnvId)).Utf8(),
        true);
    AddCaseAssertion(record, "env.still_exists",
                     !McpResultIsToolError(stillExists));
    record.summary = "destroy without confirm rejected";
  });

  RunMcpCase(cases, "globaladmin.env-destroy", "globaladmin",
             "destroy admin env", [&](McpCaseRecord &record) {
    if (createdEnvId.empty()) {
      record.status = "unsupported";
      record.capabilityStatus = "unsupported";
      record.summary = "no created admin env";
      return;
    }
    rapidjson::Document destroyed = CallMcpTool(
        port, record, global, "env.destroy",
        Format(R"({{"envId":"{}","confirmDestroy":true}})",
               StringFromUtf8(createdEnvId))
            .Utf8(),
        true);
    std::string code;
    std::string message;
    if (McpResultIsToolError(destroyed, &code, &message)) {
      record.details.push_back("backend message: " + message);
      if (IsGlobalAdminOptionalToolError(code)) {
        record.status = "unsupported";
        record.capabilityStatus = "unsupported";
        record.summary = "env.destroy denied: " + code;
        return;
      }
      AddCaseAssertion(record, "env.destroy.no_unexpected_error", false,
                       code + " " + message);
      return;
    }
    AssertNoForbiddenPublicTokens(record, JsonToString(destroyed, false));
    createdEnvId.clear();
    record.summary = "admin test environment destroyed";
  });

  RunMcpCase(cases, "globaladmin.task-list", "globaladmin",
             "task.list bounded", [&](McpCaseRecord &record) {
    rapidjson::Document doc = CallMcpTool(
        port, record, global, "task.list", R"({"limit":20})");
    AddCaseAssertion(record, "task_list.result", doc.HasMember("result"));
    AssertNoForbiddenPublicTokens(record, JsonToString(doc, false));
    record.summary = "task.list returned bounded public data";
  });

  RunMcpCase(cases, "globaladmin.browser-cleanup-guard", "globaladmin",
             "browser.cleanup confirm gap evidence", [&](McpCaseRecord &record) {
    rapidjson::Document doc = CallMcpTool(
        port, record, global, "browser.cleanup",
        R"({"envIds":[],"cores":[]})", true);
    std::string code;
    if (McpResultIsToolError(doc, &code) && code != "UNSUPPORTED_CAPABILITY") {
      record.details.push_back("browser.cleanup returned tool error: " + code);
    }
    AssertNoForbiddenPublicTokens(record, JsonToString(doc, false));
    record.details.push_back(
        "S5: browser.cleanup currently has no confirmDestroy-style guard");
    record.summary = "browser.cleanup confirm asymmetry recorded";
  });

  if (!createdEnvId.empty())
    DestroyAdminEnvBestEffort(port, global, createdEnvId);
  CloseMcpSessionBestEffort(port, global);
}

void RunSingleEnvSuiteCases(std::uint16_t port, const std::string &envId,
                            const McpFixturePaths &fixture,
                            std::vector<McpCaseRecord> &cases) {
  if (envId.empty())
    return;
  const std::string path = "/sdk/v1/mcp/env/" + envId;
  McpSession session;
  int page = 1;
  std::string oldRef;

  RunMcpCase(cases, "single.initialize", "single", "Single initialize",
             [&](McpCaseRecord &record) {
    session = InitializeMcpSession(port, record, path);
    record.summary = "single-env MCP session initialized";
  });
  if (session.sessionId.empty())
    return;

  RunMcpCase(cases, "single.tools.list", "single", "Single tools/list",
             [&](McpCaseRecord &record) {
    rapidjson::Document doc = ListMcpTools(port, record, session);
    const auto names = ExtractToolNames(doc);
    AddCaseAssertion(record, "single.tools.exact_16",
                     ToolNamesEqual(names, McpToolNames()),
                     JoinToolNames(names));
    for (const char *globalTool : McpGlobalToolNames()) {
      AddCaseAssertion(record, std::string("single.no_global_tool.") + globalTool,
                       !ContainsToolName(McpToolNames(), globalTool),
                       globalTool);
    }
    std::string schemaError;
    AddCaseAssertion(record, "single.tools.schemas",
                     ToolsHaveObjectSchemas(doc, McpToolNames(), &schemaError),
                     schemaError);
    record.summary = "single-env BrowserOS tool surface is 16 tools";
  });

  RunMcpCase(cases, "single.tabs-and-navigation", "single",
             "tabs active + navigate fixture", [&](McpCaseRecord &record) {
    CallMcpTool(port, record, session, "tabs", R"({"action":"list"})");
    rapidjson::Document active =
        CallMcpTool(port, record, session, "tabs", R"({"action":"current"})");
    const auto *structured = McpStructuredContent(active);
    int detectedPage = 0;
    if (structured)
      JsonFindPositiveIntByKey(*structured, {"page", "pageId"}, &detectedPage);
    if (detectedPage <= 0) {
      rapidjson::Document created = CallMcpTool(
          port, record, session, "tabs",
          Format(R"({{"action":"new","url":"{}"}})",
                 StringFromUtf8(fixture.url))
              .Utf8());
      structured = McpStructuredContent(created);
      if (structured)
        JsonFindPositiveIntByKey(*structured, {"page", "pageId"}, &detectedPage);
    }
    AddCaseAssertion(record, "tabs.page", detectedPage > 0);
    page = detectedPage;
    CallMcpTool(port, record, session, "navigate",
                Format(R"({{"page":{},"action":"url","url":"{}"}})", page,
                       StringFromUtf8(fixture.url))
                    .Utf8());
    CallMcpTool(port, record, session, "wait",
                Format(R"({{"page":{},"for":"selector","value":"#product-search","timeout":15000}})",
                       page)
                    .Utf8());
    record.summary = "fixture page loaded";
  });

  RunMcpCase(cases, "single.contract.invalid-hidden-arg", "single",
             "hidden targetId rejected", [&](McpCaseRecord &record) {
    rapidjson::Document rejected = CallMcpTool(
        port, record, session, "snapshot",
        Format(R"({{"page":{},"targetId":"forbidden"}})", page).Utf8(), true);
    ExpectToolError(record, rejected, "INVALID_PARAMS");
    record.summary = "hidden targetId rejected";
  });

  std::string searchRef;
  std::string customerRef;
  std::string priorityRef;
  std::string termsRef;
  std::string uploadRef;
  std::string downloadRef;
  std::string submitRef;
  auto refreshRefs = [&](McpCaseRecord &record) {
    rapidjson::Document snap = CallMcpTool(
        port, record, session, "snapshot",
        Format(R"({{"page":{}}})", page).Utf8());
    const std::string snapshot = ExtractSnapshotText(snap);
    AddCaseAssertion(record, "snapshot.text", !snapshot.empty());
    const auto *structured = McpStructuredContent(snap);
    std::string structuredError;
    AddCaseAssertion(record, "snapshot.structured.keys",
                     structured && StructuredHasOnlyKeys(
                                       *structured, {"page", "snapshot"},
                                       &structuredError),
                     structuredError);
    std::string refError;
    AddCaseAssertion(record, "snapshot.refs.browseros",
                     SnapshotRefsAreBrowserOsStyle(snapshot, &refError),
                     refError);
    AssertNoForbiddenPublicTokens(record, JsonToString(snap, false));
    searchRef = FindBrowserOsRefByText(snapshot, "Product Search");
    customerRef = FindBrowserOsRefByText(snapshot, "Customer Name");
    priorityRef = FindBrowserOsRefByText(snapshot, "Priority Select");
    termsRef = FindBrowserOsRefByText(snapshot, "Accept Terms");
    uploadRef = FindBrowserOsRefByText(snapshot, "Upload Receipt");
    downloadRef = FindBrowserOsRefByText(snapshot, "Download Receipt");
    submitRef = FindBrowserOsRefByText(snapshot, "Submit Order");
    AddCaseAssertion(record, "snapshot.search_ref", !searchRef.empty());
    AddCaseAssertion(record, "snapshot.customer_ref", !customerRef.empty());
    AddCaseAssertion(record, "snapshot.priority_ref", !priorityRef.empty());
    AddCaseAssertion(record, "snapshot.terms_ref", !termsRef.empty());
    AddCaseAssertion(record, "snapshot.download_ref", !downloadRef.empty());
    AddCaseAssertion(record, "snapshot.submit_ref", !submitRef.empty());
    if (oldRef.empty())
      oldRef = searchRef;
  };

  RunMcpCase(cases, "single.snapshot-ref-contract", "single",
             "snapshot ref contract", [&](McpCaseRecord &record) {
    refreshRefs(record);
    record.summary = "snapshot uses BrowserOS [ref=eN] text refs";
  });

  RunMcpCase(cases, "single.read-grep", "single", "read and grep",
             [&](McpCaseRecord &record) {
    rapidjson::Document read = CallMcpTool(
        port, record, session, "read",
        Format(R"({{"page":{},"format":"markdown","includeLinks":true}})",
               page)
            .Utf8());
    AddCaseAssertion(record, "read.fixture_text",
                     JsonToString(read, false).find("OrbitBridge") !=
                         std::string::npos);
    rapidjson::Document grep = CallMcpTool(
        port, record, session, "grep",
        Format(R"({{"page":{},"pattern":"OrbitBridge","over":"content","limit":10}})",
               page)
            .Utf8());
    AddCaseAssertion(record, "grep.matches",
                     JsonToString(grep, false).find("OrbitBridge") !=
                         std::string::npos);
    CallMcpTool(port, record, session, "grep",
                Format(R"({{"page":{},"pattern":"OrbitBridge","limit":10}})",
                       page)
                    .Utf8());
    AssertNoForbiddenPublicTokens(record, JsonToString(read, false));
    AssertNoForbiddenPublicTokens(record, JsonToString(grep, false));
    record.summary = "read/grep saw fixture content";
  });

  RunMcpCase(cases, "single.act-form", "single", "act form workflow",
             [&](McpCaseRecord &record) {
    refreshRefs(record);
    CallMcpTool(port, record, session, "act",
                Format(R"({{"page":{},"kind":"fill","ref":"{}","value":"invoice"}})",
                       page, StringFromUtf8(searchRef))
                    .Utf8());
    CallMcpTool(port, record, session, "wait",
                Format(R"({{"page":{},"for":"text","value":"Invoice Alpha","timeout":15000}})",
                       page)
                    .Utf8());
    rapidjson::Document snap = CallMcpTool(
        port, record, session, "snapshot",
        Format(R"({{"page":{}}})", page).Utf8());
    const std::string detailRef =
        FindBrowserOsRefByText(ExtractSnapshotText(snap),
                               "Open Detail Invoice Alpha");
    AddCaseAssertion(record, "detail.ref", !detailRef.empty());
    CallMcpTool(port, record, session, "act",
                Format(R"({{"page":{},"kind":"hover","ref":"{}"}})", page,
                       StringFromUtf8(detailRef))
                    .Utf8());
    CallMcpTool(port, record, session, "act",
                Format(R"({{"page":{},"kind":"click","ref":"{}"}})", page,
                       StringFromUtf8(detailRef))
                    .Utf8());
    CallMcpTool(port, record, session, "act",
                Format(R"({{"page":{},"kind":"fill","ref":"{}","value":"BroSTU MCP Operator"}})",
                       page, StringFromUtf8(customerRef))
                    .Utf8());
    CallMcpTool(port, record, session, "act",
                Format(R"({{"page":{},"kind":"select","ref":"{}","value":"rush"}})",
                       page, StringFromUtf8(priorityRef))
                    .Utf8());
    CallMcpTool(port, record, session, "act",
                Format(R"({{"page":{},"kind":"check","ref":"{}"}})", page,
                       StringFromUtf8(termsRef))
                    .Utf8());
    CallMcpTool(port, record, session, "act",
                Format(R"({{"page":{},"kind":"press","ref":"{}","key":"End"}})",
                       page, StringFromUtf8(customerRef))
                    .Utf8());
    rapidjson::Document state = CallMcpTool(
        port, record, session, "evaluate",
        Format(R"json({{"page":{},"code":"return window.__BROSTU_MCP_FIXTURE__.summary();","timeout":5000}})json",
               page)
            .Utf8());
    const std::string stateJson = JsonToString(state, false);
    AddCaseAssertion(record, "form.customer",
                     stateJson.find("BroSTU MCP Operator") != std::string::npos);
    AddCaseAssertion(record, "form.priority",
                     stateJson.find("rush") != std::string::npos);
    record.summary = "form refs acted deterministically";
  });

  RunMcpCase(cases, "single.upload", "single", "upload fixture",
             [&](McpCaseRecord &record) {
    if (uploadRef.empty())
      refreshRefs(record);
    rapidjson::Document doc = CallMcpTool(
        port, record, session, "upload",
        Format(R"({{"page":{},"ref":"{}","files":["{}"]}})", page,
               StringFromUtf8(uploadRef),
               StringFromUtf8(PathForJson(fixture.upload)))
            .Utf8(),
        true);
    std::string code;
    if (McpResultIsToolError(doc, &code) && code == "UNSUPPORTED_CAPABILITY") {
      record.status = "unsupported";
      record.capabilityStatus = "unsupported";
      record.summary = "UNSUPPORTED_CAPABILITY";
      return;
    }
    AddCaseAssertion(record, "upload.not_error", !McpResultIsToolError(doc));
    const std::string body = JsonToString(doc, false);
    AssertNoForbiddenPublicTokens(record, body);
    AddCaseAssertion(record, "upload.no_full_path",
                     body.find(PathForJson(fixture.upload)) ==
                         std::string::npos);
    record.summary = "upload accepted";
  });

  RunMcpCase(cases, "single.submit-wait", "single", "submit and wait",
             [&](McpCaseRecord &record) {
    if (submitRef.empty())
      refreshRefs(record);
    CallMcpTool(port, record, session, "act",
                Format(R"({{"page":{},"kind":"click","ref":"{}"}})", page,
                       StringFromUtf8(submitRef))
                    .Utf8());
    CallMcpTool(port, record, session, "wait",
                Format(R"({{"page":{},"for":"text","value":"Order submitted for BroSTU MCP Operator","timeout":15000}})",
                       page)
                    .Utf8());
    CallMcpTool(port, record, session, "act",
                Format(R"({{"page":{},"kind":"scroll","amount":1400}})", page)
                    .Utf8());
    CallMcpTool(port, record, session, "wait",
                Format(R"mcp({{"page":{},"for":"selector","value":"#delayed-ready:not([hidden])","timeout":15000}})mcp",
                       page)
                    .Utf8());
    record.summary = "submit/wait/scroll completed";
  });

  RunMcpCase(cases, "single.evaluate-run", "single", "evaluate and run",
             [&](McpCaseRecord &record) {
    rapidjson::Document eval = CallMcpTool(
        port, record, session, "evaluate",
        Format(R"json({{"page":{},"code":"return window.__BROSTU_MCP_FIXTURE__.summary();","timeout":5000}})json",
               page)
            .Utf8());
    AddCaseAssertion(record, "evaluate.summary",
                     JsonToString(eval, false).find("BroSTU MCP Operator") !=
                         std::string::npos);
    rapidjson::Document run = CallMcpTool(
        port, record, session, "run",
        R"({"code":"return { ok: true, source: 'brostu-mcp' };","timeout":5000})");
    AddCaseAssertion(record, "run.page_context",
                     JsonToString(run, false).find("brostu-mcp") !=
                         std::string::npos);
    record.summary = "page JS evaluate/run completed";
  });

  RunMcpCase(cases, "single.diff-screenshot-pdf", "single",
             "diff screenshot pdf", [&](McpCaseRecord &record) {
    CallMcpTool(port, record, session, "diff",
                Format(R"({{"page":{}}})", page).Utf8());
    CallMcpTool(port, record, session, "screenshot",
                Format(R"({{"page":{},"format":"png","fullPage":false}})",
                       page)
                    .Utf8());
    rapidjson::Document pdf = CallMcpTool(
        port, record, session, "pdf",
        Format(R"({{"page":{},"printBackground":true}})", page).Utf8(), true);
    std::string code;
    if (McpResultIsToolError(pdf, &code) && code == "UNSUPPORTED_CAPABILITY") {
      record.status = "unsupported";
      record.capabilityStatus = "unsupported";
      record.summary = "pdf UNSUPPORTED_CAPABILITY after diff/screenshot pass";
      return;
    }
    AddCaseAssertion(record, "pdf.not_error", !McpResultIsToolError(pdf));
    record.summary = "diff screenshot pdf completed";
  });

  RunMcpCase(cases, "single.download", "single", "download basename contract",
             [&](McpCaseRecord &record) {
    if (downloadRef.empty())
      refreshRefs(record);
    rapidjson::Document doc = CallMcpTool(
        port, record, session, "download",
        Format(R"({{"page":{},"ref":"{}","timeout":15000}})", page,
               StringFromUtf8(downloadRef))
            .Utf8(),
        true);
    std::string code;
    if (McpResultIsToolError(doc, &code) && code == "UNSUPPORTED_CAPABILITY") {
      record.status = "unsupported";
      record.capabilityStatus = "unsupported";
      record.summary = "UNSUPPORTED_CAPABILITY";
      return;
    }
    AddCaseAssertion(record, "download.not_error", !McpResultIsToolError(doc));
    const std::string body = JsonToString(doc, false);
    AssertNoForbiddenPublicTokens(record, body);
    const auto *structured = McpStructuredContent(doc);
    AddCaseAssertion(record, "download.structured", structured != nullptr);
    const std::string filename =
        structured ? JsonStringMember(*structured, "filename") : "";
    const std::string basename =
        structured ? JsonStringMember(*structured, "basename") : "";
    const std::string publicName = filename.empty() ? basename : filename;
    AddCaseAssertion(record, "download.filename_or_basename.basename",
                     LooksLikeBasenameOnly(publicName),
                     publicName.empty() ? "filename/basename missing"
                                        : publicName);
    if (structured && structured->IsObject() && structured->HasMember("path")) {
      const std::string path = JsonStringMember(*structured, "path");
      AddCaseAssertion(record, "download.path.basename",
                       LooksLikeBasenameOnly(path), path);
    }
    std::uint64_t bytes = 0;
    AddCaseAssertion(record, "download.bytes.non_negative_integer",
                     structured &&
                         JsonNonNegativeIntegerMember(*structured, "bytes",
                                                      &bytes));
    record.summary = "download public response is basename-only";
  });

  RunMcpCase(cases, "single.tabs-tab-groups-windows", "single",
             "tabs tab_groups windows", [&](McpCaseRecord &record) {
    rapidjson::Document created = CallMcpTool(
        port, record, session, "tabs",
        Format(R"({{"action":"new","url":"{}#detail"}})",
               StringFromUtf8(fixture.url))
            .Utf8());
    const auto *structured = McpStructuredContent(created);
    int extraPage = 0;
    if (structured)
      JsonFindPositiveIntByKey(*structured, {"page", "pageId"}, &extraPage);
    AddCaseAssertion(record, "tabs.new.page", extraPage > 0);
    CallMcpTool(port, record, session, "wait",
                Format(R"({{"page":{},"for":"text","value":"Secondary detail workspace","timeout":15000}})",
                       extraPage)
                    .Utf8());
    rapidjson::Document groups = CallMcpTool(
        port, record, session, "tab_groups",
        Format(R"({{"action":"create","pages":[{},{}],"title":"BroSTU MCP","color":"blue"}})",
               page, extraPage)
            .Utf8(),
        true);
    std::string code;
    if (McpResultIsToolError(groups, &code)) {
      if (code == "UNSUPPORTED_CAPABILITY") {
        record.details.push_back("tab_groups unsupported");
      } else {
        AddCaseAssertion(record, "tab_groups.no_unexpected_error", false, code);
      }
    }
    rapidjson::Document windows = CallMcpTool(
        port, record, session, "windows", R"({"action":"list"})", true);
    if (McpResultIsToolError(windows, &code)) {
      if (code == "UNSUPPORTED_CAPABILITY") {
        record.details.push_back("windows unsupported");
      } else {
        AddCaseAssertion(record, "windows.no_unexpected_error", false, code);
      }
    }
    CallMcpTool(port, record, session, "tabs",
                Format(R"({{"action":"close","page":{}}})", extraPage).Utf8());
    rapidjson::Document closed = CallMcpTool(
        port, record, session, "read",
        Format(R"({{"page":{}}})", extraPage).Utf8(), true);
    ExpectToolError(record, closed, "PAGE_NOT_FOUND");
    record.summary = "tab lifecycle and closed-page boundary passed";
  });

  RunMcpCase(cases, "single.ref-boundaries", "single", "stale ref boundary",
             [&](McpCaseRecord &record) {
    if (oldRef.empty())
      refreshRefs(record);
    McpSession second = InitializeMcpSession(port, record, path);
    rapidjson::Document cross = CallMcpTool(
        port, record, second, "act",
        Format(R"({{"page":{},"kind":"click","ref":"{}"}})", page,
               StringFromUtf8(oldRef))
            .Utf8(),
        true);
    std::string crossCode;
    McpResultIsToolError(cross, &crossCode);
    AddCaseAssertion(record, "cross_session.ref.rejected",
                     crossCode == "REF_FORBIDDEN" ||
                         crossCode == "SESSION_FORBIDDEN" ||
                         crossCode == "PAGE_FORBIDDEN",
                     crossCode);
    CloseMcpSessionBestEffort(port, second);
    CallMcpTool(port, record, session, "navigate",
                Format(R"({{"page":{},"action":"reload"}})", page).Utf8());
    rapidjson::Document stale = CallMcpTool(
        port, record, session, "act",
        Format(R"({{"page":{},"kind":"click","ref":"{}"}})", page,
               StringFromUtf8(oldRef))
            .Utf8(),
        true);
    std::string code;
    McpResultIsToolError(stale, &code);
    AddCaseAssertion(record, "stale.ref.rejected",
                     code == "STALE_REF" || code == "REF_NOT_FOUND" ||
                         code == "INVALID_REF",
                     code);
    record.summary = "old ref rejected after reload";
  });

  RunMcpCase(cases, "single.final-close", "single", "close MCP session",
             [&](McpCaseRecord &record) {
    McpHttpResult closed =
        RunMcpRequest(port, record, "DELETE", session.path, {},
                      session.sessionId, session.protocolVersion);
    AddCaseAssertion(record, "close.http_2xx",
                     closed.status >= 200 && closed.status < 300,
                     std::to_string(closed.status));
    session.sessionId.clear();
    record.summary = "single-env MCP session closed";
  });

  CloseMcpSessionBestEffort(port, session);
}

McpDeterministicRunResult RunMcpDeterministicSuiteInternal(
    std::uint16_t port, const std::string &envId, const std::string &suite,
    const std::string &uploadFixturePath,
    std::shared_ptr<std::atomic_bool> cancel = nullptr) {
  McpDeterministicRunResult result;
  result.startedAt = wxui::WxStringToUtf8(wxDateTime::UNow().FormatISOCombined('T'));
  result.suite = suite;
  std::vector<McpCaseRecord> cases;
  auto previousCancel = g_mcpRunCancel;
  g_mcpRunCancel = std::move(cancel);
  try {
    if (port == 0) {
      RunMcpCase(cases, "preflight.sdk-port", "preflight", "SDK WebAPI port",
                 [](McpCaseRecord &) {
        throw std::runtime_error("SDK WebAPI port is 0; initialize BroSDK first");
      });
      FinalizeMcpRunResult(result, cases, port);
      g_mcpRunCancel = previousCancel;
      return result;
    }

    const bool wantsAll = suite == "all" || suite.empty();
    const bool wantsGlobal = wantsAll || suite == "global";
    const bool wantsSingle = wantsAll || suite == "single";
    const bool wantsLifecycle = suite == "global-lifecycle";
    const bool wantsProtocol = wantsAll || suite == "protocol";
    const bool wantsResources = wantsAll || suite == "resources";
    const bool wantsConcurrency = wantsAll || suite == "concurrency";
    const bool wantsGlobalAdmin = suite == "globaladmin";
    McpFixturePaths fixture = GenerateMcpFixtureFiles(uploadFixturePath);
    if (wantsGlobal || wantsLifecycle)
      RunGlobalSuiteCases(port, envId, wantsLifecycle, cases);
    if (wantsSingle)
      RunSingleEnvSuiteCases(port, envId, fixture, cases);
    if (wantsProtocol)
      RunProtocolSuiteCases(port, envId, cases);
    if (wantsResources)
      RunResourcesSuiteCases(port, envId, fixture, cases);
    if (wantsConcurrency)
      RunConcurrencySuiteCases(port, envId, fixture, cases);
    if (wantsGlobalAdmin)
      RunGlobalAdminSuiteCases(port, cases);
    result.stopRequested = g_mcpRunCancel && g_mcpRunCancel->load();
    FinalizeMcpRunResult(result, cases, port);
  } catch (const std::exception &ex) {
    const std::string message = ex.what();
    RunMcpCase(cases, "runner.unhandled-exception", "runner",
               "runner top-level exception",
               [&](McpCaseRecord &) { throw std::runtime_error(message); });
    result.stopRequested = g_mcpRunCancel && g_mcpRunCancel->load();
    FinalizeMcpRunResult(result, cases, port);
  }
  g_mcpRunCancel = previousCancel;
  return result;
}

McpDeterministicRunResult MakeMcpDetachedWorkerFailedResult(
    const std::string &suite, std::uint16_t port, const std::string &message) {
  McpDeterministicRunResult result;
  result.startedAt =
      wxui::WxStringToUtf8(wxDateTime::UNow().FormatISOCombined('T'));
  result.finishedAt = result.startedAt;
  result.suite = suite;
  result.ok = false;
  McpCaseRecord record;
  record.id = "runner.detached-worker-exception";
  record.suite = "runner";
  record.title = "detached worker top-level exception";
  record.status = "failed";
  record.capabilityStatus = "failed";
  record.summary = message;
  record.details.push_back("failure: " + message);
  std::vector<McpCaseRecord> cases;
  cases.push_back(record);
  try {
    FinalizeMcpRunResult(result, cases, port);
    return result;
  } catch (const std::exception &ex) {
    result.finishedAt =
        wxui::WxStringToUtf8(wxDateTime::UNow().FormatISOCombined('T'));
    result.reportPath.clear();
    result.summary =
        "FAIL cases=1 failed=1 report=(not written): " + message;
    result.caseRows = {{"failed", "runner", record.id, "0ms", message}};
    result.caseDetails = {record.id + " / " + record.title +
                          "\nstatus: failed\ncapabilityStatus: failed\n\n" +
                          "Details:\n - " + message +
                          "\n - secondary report failure: " + ex.what() +
                          "\n"};
    rapidjson::Document doc(rapidjson::kObjectType);
    auto &allocator = doc.GetAllocator();
    AddStringMember(doc, "schemaVersion", "brostu-mcp-workbench-v2",
                    allocator);
    doc.AddMember("ok", false, allocator);
    AddStringMember(doc, "suite", suite, allocator);
    doc.AddMember("sdkPort", port, allocator);
    AddStringMember(doc, "fatalError", message, allocator);
    AddStringMember(doc, "reportWriteError", ex.what(), allocator);
    result.reportJson = JsonToString(doc, true);
    return result;
  } catch (...) {
    result.finishedAt =
        wxui::WxStringToUtf8(wxDateTime::UNow().FormatISOCombined('T'));
    result.reportPath.clear();
    result.summary =
        "FAIL cases=1 failed=1 report=(not written): " + message;
    result.caseRows = {{"failed", "runner", record.id, "0ms", message}};
    result.caseDetails = {record.id + " / " + record.title +
                          "\nstatus: failed\ncapabilityStatus: failed\n\n" +
                          "Details:\n - " + message +
                          "\n - secondary report failure: unknown\n"};
    rapidjson::Document doc(rapidjson::kObjectType);
    auto &allocator = doc.GetAllocator();
    AddStringMember(doc, "schemaVersion", "brostu-mcp-workbench-v2",
                    allocator);
    doc.AddMember("ok", false, allocator);
    AddStringMember(doc, "suite", suite, allocator);
    doc.AddMember("sdkPort", port, allocator);
    AddStringMember(doc, "fatalError", message, allocator);
    AddStringMember(doc, "reportWriteError", "unknown", allocator);
    result.reportJson = JsonToString(doc, true);
    return result;
  }
}

std::string BuildPageEnvRequestJson(int page, int pageSize) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  AddStringMember(doc, "customerId", "", allocator);
  doc.AddMember("envIds", rapidjson::Value(rapidjson::kArrayType), allocator);
  doc.AddMember("pageIndex", page, allocator);
  doc.AddMember("page", page, allocator);
  doc.AddMember("pageSize", pageSize, allocator);
  return JsonToString(doc, true);
}

std::string
BuildEnvGetInfoRequestJson(std::uint64_t envId = 2051160565136494592ULL) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  doc.AddMember("envId", rapidjson::Value(envId), allocator);
  AddStringMember(doc, "os", "Windows", allocator);
  return JsonToString(doc, true);
}

std::string BuildEnvGetInfoRequestJson(const std::string &envId) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  AddEnvIdMember(doc, "envId", envId, true, allocator);
  AddStringMember(doc, "os", "Windows", allocator);
  return JsonToString(doc, true);
}

std::string BuildEnvCreateRequestJson() {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  AddStringMember(doc, "topic", "proxy", allocator);
  AddStringMember(doc, "envName", "", allocator);
  AddStringMember(doc, "remark", "brostu-demo", allocator);
  AddStringMember(doc, "customerId", "testId", allocator);
  AddStringMember(doc, "proxy", "", allocator);
  AddStringMember(doc, "bridgeProxy", "", allocator);

  rapidjson::Value finger(rapidjson::kObjectType);
  AddStringMember(finger, "system", "Windows 10", allocator);
  AddStringMember(finger, "kernel", "Chrome", allocator);
  AddStringMember(finger, "kernelVersion", "134", allocator);
  AddStringMember(finger, "uaVersion", "134", allocator);
  rapidjson::Value languages(rapidjson::kArrayType);
  languages.PushBack(rapidjson::Value("zh-CN", allocator), allocator);
  languages.PushBack(rapidjson::Value("zh", allocator), allocator);
  finger.AddMember("language", languages, allocator);
  AddStringMember(finger, "dpi", "default", allocator);
  finger.AddMember("fontFinger", 1, allocator);
  finger.AddMember("webRTC", 5, allocator);
  finger.AddMember("canvas", 4, allocator);
  finger.AddMember("webGl", 1, allocator);
  finger.AddMember("webGlInfo", 2, allocator);
  finger.AddMember("audioContext", 1, allocator);
  finger.AddMember("speechVoices", 2, allocator);
  finger.AddMember("mediaDevice", 2, allocator);
  finger.AddMember("cpu", 4, allocator);
  finger.AddMember("mem", 8, allocator);
  finger.AddMember("hardware", 1, allocator);
  finger.AddMember("bluetooth", 2, allocator);
  finger.AddMember("doNotTrack", 2, allocator);
  finger.AddMember("enableScanPort", 1, allocator);
  finger.AddMember("enableOpen", 1, allocator);
  finger.AddMember("enableNotice", 1, allocator);
  finger.AddMember("enablePic", 2, allocator);
  finger.AddMember("enableGc", 2, allocator);
  finger.AddMember("gcTime", 1, allocator);
  finger.AddMember("battery", 1, allocator);
  finger.AddMember("enableSound", 2, allocator);
  finger.AddMember("enableVideo", 2, allocator);
  finger.AddMember("searchEngine", 1, allocator);
  finger.AddMember("translateLang", 1, allocator);
  finger.AddMember("enableStorage", 1, allocator);
  finger.AddMember("enableDevtools", 2, allocator);
  finger.AddMember("clearCookie", 2, allocator);
  finger.AddMember("clearStorage", 2, allocator);
  finger.AddMember("shortName", 2, allocator);

  rapidjson::Value geographic(rapidjson::kObjectType);
  geographic.AddMember("enable", 1, allocator);
  geographic.AddMember("useip", 1, allocator);
  finger.AddMember("geographic", geographic, allocator);

  rapidjson::Value font(rapidjson::kObjectType);
  font.AddMember("enable", 1, allocator);
  finger.AddMember("font", font, allocator);

  doc.AddMember("finger", finger, allocator);
  return JsonToString(doc, true);
}

std::string BuildNetworkDiagnosticsRequestJson(
    const std::string &proxy = {}, const std::string &bridgeProxy = {},
    const std::string &url = "https://myip.ipipv.com") {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  AddStringMember(doc, "proxy", proxy, allocator);
  AddStringMember(doc, "bridgeProxy", bridgeProxy, allocator);
  AddStringMember(doc, "url", url, allocator);
  return JsonToString(doc, true);
}

std::string BuildBrowserOpenRequestJson(const std::string &envId,
                                        const std::vector<std::string> &urls,
                                        const std::vector<std::string> &args);

std::string BuildBrowserOpenRequestJson(
    const std::vector<std::string> &envIds, const std::vector<std::string> &urls,
    const std::vector<std::string> &args);

std::string BuildBrowserOpenRequestJson(const std::string &envId,
                                        const std::string &url) {
  std::vector<std::string> urls;
  if (!url.empty())
    urls.push_back(url);
  return BuildBrowserOpenRequestJson(
      envId, urls, {"--no-first-run", "--no-default-browser-check"});
}

std::string BuildBrowserOpenRequestJson(const std::string &envId,
                                        const std::vector<std::string> &urls,
                                        const std::vector<std::string> &args) {
  return BuildBrowserOpenRequestJson(std::vector<std::string>{envId}, urls,
                                     args);
}

std::string BuildBrowserOpenRequestJson(
    const std::vector<std::string> &envIds, const std::vector<std::string> &urls,
    const std::vector<std::string> &args) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();

  rapidjson::Value envs(rapidjson::kArrayType);
  for (const auto &envId : envIds) {
    const std::string normalizedEnvId = TrimUtf8(envId);
    if (normalizedEnvId.empty()) {
      continue;
    }

    rapidjson::Value env(rapidjson::kObjectType);
    AddStringMember(env, "envId", normalizedEnvId, allocator);

    rapidjson::Value jsonArgs(rapidjson::kArrayType);
    for (const auto &arg : args) {
      const std::string normalizedArg = NormalizeCommandArgText(arg);
      jsonArgs.PushBack(rapidjson::Value(
                            normalizedArg.c_str(),
                            static_cast<rapidjson::SizeType>(
                                normalizedArg.size()),
                            allocator),
                        allocator);
    }
    env.AddMember("args", jsonArgs, allocator);

    if (!urls.empty()) {
      rapidjson::Value jsonUrls(rapidjson::kArrayType);
      for (const auto &url : urls) {
        jsonUrls.PushBack(
            rapidjson::Value(url.c_str(),
                             static_cast<rapidjson::SizeType>(url.size()),
                             allocator),
            allocator);
      }
      env.AddMember("urls", jsonUrls, allocator);
    }
    envs.PushBack(env, allocator);
  }
  doc.AddMember("envs", envs, allocator);
  return JsonToString(doc, true);
}

std::string BuildBrowserOpenRequestJson(const std::string &envId) {
  return BuildBrowserOpenRequestJson(envId, kDefaultBrowserOpenUrl);
}

std::string BuildBrowserCloseRequestJson(const std::string &envId) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  rapidjson::Value envs(rapidjson::kArrayType);
  envs.PushBack(rapidjson::Value(envId.c_str(),
                                 static_cast<rapidjson::SizeType>(envId.size()),
                                 allocator),
                allocator);
  doc.AddMember("envs", envs, allocator);
  return JsonToString(doc, true);
}

std::string BuildBrowserCleanupRequestJson(
    const std::vector<std::string> &envIds) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  rapidjson::Value envs(rapidjson::kArrayType);
  for (const auto &envId : envIds) {
    const std::string normalizedEnvId = TrimUtf8(envId);
    if (normalizedEnvId.empty()) {
      continue;
    }
    envs.PushBack(
        rapidjson::Value(normalizedEnvId.c_str(),
                         static_cast<rapidjson::SizeType>(
                             normalizedEnvId.size()),
                         allocator),
        allocator);
  }
  doc.AddMember("envs", envs, allocator);
  return JsonToString(doc, true);
}

std::string BuildBrowserCleanupRequestJson(const std::string &envId) {
  return BuildBrowserCleanupRequestJson(std::vector<std::string>{envId});
}

std::unordered_set<std::string>
ExtractBrowserCleanupBlockedEnvIds(const BroSDK::Result &result) {
  std::unordered_set<std::string> blocked;
  const std::string response = result.response.Utf8();
  rapidjson::Document doc;
  if (response.empty() ||
      doc.Parse(response.data(), response.size()).HasParseError() ||
      !doc.IsObject()) {
    return blocked;
  }
  const auto dataIt = doc.FindMember("data");
  if (dataIt == doc.MemberEnd() || !dataIt->value.IsObject()) {
    return blocked;
  }
  const auto resultsIt = dataIt->value.FindMember("results");
  if (resultsIt == dataIt->value.MemberEnd() || !resultsIt->value.IsArray()) {
    return blocked;
  }

  for (const auto &item : resultsIt->value.GetArray()) {
    if (!item.IsObject()) {
      continue;
    }
    std::string envId;
    for (const char *name : {"envId", "envID", "environmentId", "id"}) {
      const auto envIt = item.FindMember(name);
      if (envIt != item.MemberEnd()) {
        envId = TrimUtf8(JsonScalarToString(envIt->value));
        if (!envId.empty()) {
          break;
        }
      }
    }
    if (envId.empty()) {
      continue;
    }
    int code = 0;
    const auto codeIt = item.FindMember("code");
    if (codeIt != item.MemberEnd()) {
      code = stl::Utils::StringToInteger<int>(
          JsonScalarToString(codeIt->value), 0);
    }
    std::string status;
    const auto statusIt = item.FindMember("status");
    if (statusIt != item.MemberEnd()) {
      status = ToLowerAscii(TrimUtf8(JsonScalarToString(statusIt->value)));
    }
    if (code != 0 || status == "busy" || status == "failed" ||
        status == "invalid") {
      blocked.insert(envId);
    }
  }
  return blocked;
}

rapidjson::Value
BuildDefaultEnvUpdateFinger(rapidjson::Document::AllocatorType &allocator) {
  rapidjson::Value finger(rapidjson::kObjectType);
  AddStringMember(finger, "system", "Windows 10", allocator);
  AddStringMember(finger, "kernel", "Chrome", allocator);
  AddStringMember(finger, "kernelVersion", "134", allocator);
  AddStringMember(finger, "uaVersion", "134", allocator);
  finger.AddMember("language", rapidjson::Value(rapidjson::kArrayType),
                   allocator);
  AddStringMember(finger, "zone", "", allocator);

  rapidjson::Value geographic(rapidjson::kObjectType);
  geographic.AddMember("enable", 1, allocator);
  geographic.AddMember("useip", 1, allocator);
  AddStringMember(geographic, "longitude", "", allocator);
  AddStringMember(geographic, "latitude", "", allocator);
  AddStringMember(geographic, "accuracy", "", allocator);
  finger.AddMember("geographic", geographic, allocator);

  AddStringMember(finger, "dpi", "default", allocator);
  finger.AddMember("fontFinger", 1, allocator);

  rapidjson::Value font(rapidjson::kObjectType);
  font.AddMember("enable", 1, allocator);
  font.AddMember("list", rapidjson::Value(rapidjson::kArrayType), allocator);
  finger.AddMember("font", font, allocator);

  finger.AddMember("webRTC", 5, allocator);
  AddStringMember(finger, "webRTCIP", "", allocator);
  finger.AddMember("canvas", 4, allocator);
  finger.AddMember("webGl", 1, allocator);
  finger.AddMember("webGlInfo", 2, allocator);
  AddStringMember(finger, "webGlVendor", "", allocator);
  AddStringMember(finger, "webGlRenderer", "", allocator);
  finger.AddMember("audioContext", 1, allocator);
  finger.AddMember("speechVoices", 2, allocator);
  finger.AddMember("mediaDevice", 2, allocator);
  finger.AddMember("cpu", 4, allocator);
  finger.AddMember("mem", 8, allocator);
  AddStringMember(finger, "deviceName", "", allocator);
  AddStringMember(finger, "mac", "", allocator);
  finger.AddMember("hardware", 1, allocator);
  finger.AddMember("bluetooth", 2, allocator);
  finger.AddMember("doNotTrack", 2, allocator);
  finger.AddMember("enableScanPort", 1, allocator);
  AddStringMember(finger, "scanPort", "", allocator);
  finger.AddMember("enableOpen", 1, allocator);
  finger.AddMember("enableNotice", 1, allocator);
  finger.AddMember("enablePic", 2, allocator);
  AddStringMember(finger, "picSize", "", allocator);
  finger.AddMember("enableGc", 2, allocator);
  finger.AddMember("gcTime", 1, allocator);
  finger.AddMember("battery", 1, allocator);
  finger.AddMember("enableSound", 2, allocator);
  finger.AddMember("enableVideo", 2, allocator);
  finger.AddMember("searchEngine", 1, allocator);
  finger.AddMember("translateLang", 1, allocator);
  finger.AddMember("enableStorage", 1, allocator);
  finger.AddMember("enableDevtools", 2, allocator);
  finger.AddMember("clearCookie", 2, allocator);
  finger.AddMember("clearStorage", 2, allocator);
  finger.AddMember("shortName", 2, allocator);
  return finger;
}

std::string BuildEnvUpdateRequestJson(const std::string &envId) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  AddStringMember(doc, "envId", envId, allocator);
  AddStringMember(doc, "serial", "", allocator);
  AddStringMember(doc, "envName", "BroSTU Updated Environment", allocator);
  AddStringMember(doc, "remark", "brostu-updated", allocator);
  AddStringMember(doc, "customerId", "testId", allocator);
  AddStringMember(doc, "proxy", "", allocator);
  AddStringMember(doc, "bridgeProxy", "", allocator);
  doc.AddMember("finger", BuildDefaultEnvUpdateFinger(allocator), allocator);
  return JsonToString(doc, true);
}

std::string BuildTokenUpdateRequestJson(const std::string &userSig) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  AddStringMember(doc, "userSig", userSig, allocator);
  return JsonToString(doc, true);
}

std::string BuildBrowserInstallRequestJson(
    const std::vector<BroSDK::InitResponse::BrowserCore> &coresToInstall);
std::string BuildBrowserCleanupCoreCacheRequestJson(
    const std::vector<BroSDK::InitResponse::BrowserCore> &coresToCleanup,
    bool cleanupAll);

std::string BrowserInstallCoreKey(
    const BroSDK::InitResponse::BrowserCore &core) {
  return ToLowerAscii(core.type.empty() ? "chrome" : core.type) + ":" +
         std::to_string(core.major);
}

std::string BrowserInstallCoreMd5(
    const BroSDK::InitResponse::BrowserCore &core) {
  return ToLowerAscii(TrimUtf8(core.md5));
}

std::string BrowserInstallCoreLabel(
    const BroSDK::InitResponse::BrowserCore &core) {
  return Format("{} {}", StringFromUtf8(core.type.empty() ? "chrome"
                                                          : core.type),
                core.major)
      .Utf8();
}

std::string JoinBrowserInstallCoreLabels(
    const std::vector<BroSDK::InitResponse::BrowserCore> &cores) {
  std::ostringstream out;
  bool first = true;
  for (const auto &core : cores) {
    if (core.major <= 0) {
      continue;
    }
    if (!first) {
      out << ", ";
    }
    first = false;
    out << BrowserInstallCoreLabel(core);
  }
  return out.str();
}

std::string BuildBrowserInstallRequestJson(
    const std::vector<BroSDK::InitResponse::BrowserCore> &coresToInstall) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();

  rapidjson::Value cores(rapidjson::kArrayType);
  for (const auto &installCore : coresToInstall) {
    if (installCore.major <= 0) {
      continue;
    }
    rapidjson::Value core(rapidjson::kObjectType);
    AddStringMember(core, "type",
                    installCore.type.empty() ? "chrome" : installCore.type,
                    allocator);
    core.AddMember("major", installCore.major, allocator);
    cores.PushBack(core, allocator);
  }
  doc.AddMember("cores", cores, allocator);
  return JsonToString(doc, true);
}

std::string BuildBrowserCleanupCoreCacheRequestJson(
    const std::vector<BroSDK::InitResponse::BrowserCore> &coresToCleanup,
    bool cleanupAll) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();

  rapidjson::Value cores(rapidjson::kArrayType);
  if (!cleanupAll) {
    std::unordered_set<int> seenMajors;
    for (const auto &cleanupCore : coresToCleanup) {
      if (cleanupCore.major <= 0) {
        continue;
      }
      if (!seenMajors.insert(cleanupCore.major).second) {
        continue;
      }
      rapidjson::Value core(rapidjson::kObjectType);
      core.AddMember("major", cleanupCore.major, allocator);
      cores.PushBack(core, allocator);
    }
  }
  doc.AddMember("cores", cores, allocator);
  return JsonToString(doc, true);
}

std::string BuildDestroyEnvRequestJson(const std::string &envId) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  AddStringMember(doc, "envId", envId, allocator);
  return JsonToString(doc, true);
}

std::string BuildBrowserEnvCheckRequestJson(const std::string &envId) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  AddStringMember(doc, "envId", envId, allocator);
  return JsonToString(doc, true);
}

std::string BuildBrowserCommandRequestJson(const std::string &envId,
                                           const std::string &method,
                                           const std::string &sessionId,
                                           const std::string &paramsJson) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  AddStringMember(doc, "envId", envId, allocator);
  AddStringMember(doc, "method", method, allocator);
  if (!TrimUtf8(sessionId).empty()) {
    AddStringMember(doc, "sessionId", sessionId, allocator);
  }

  rapidjson::Document params;
  if (!ParseJsonDocument(TrimUtf8(paramsJson).empty() ? "{}" : paramsJson,
                         params) ||
      !params.IsObject()) {
    params.SetObject();
  }
  rapidjson::Value paramsValue;
  paramsValue.CopyFrom(params, allocator);
  doc.AddMember("params", paramsValue, allocator);
  if (ShouldReloadAfterCookieSet(method)) {
    doc.AddMember("reloadAfterCookieSet", true, allocator);
  }
  return JsonToString(doc, true);
}

std::shared_ptr<wxui::TreeNode>
CreateDiagnosticTreeNode(const std::string &text, const std::string &tabName) {
  auto node = std::make_shared<wxui::TreeNode>();
  node->SetAttribute("text", text);
  node->SetAttribute("userdata", tabName);
  node->SetAttribute("height", "30");
  node->SetAttribute("textcolor", "#D8D8D8");
  node->SetAttribute("seltextcolor", "#FFFFFF");
  return node;
}

std::string DiagnosticHintForTab(const std::string &tabName) {
  if (tabName == "diagnosticTabProxy") {
    return LocalizedCopy(
        "检查代理链路、出口连通性、DNS 与代理认证状态。",
        "檢查代理鏈路、出口連通性、DNS 與代理認證狀態。",
        "Checks proxy routing, egress connectivity, DNS, and proxy auth.");
  }
  if (tabName == "diagnosticTabStorage") {
    return LocalizedCopy(
        "汇总 Cookies 与 Storage 的缓存、上传、脱敏和回调链路。",
        "彙總 Cookies 與 Storage 的快取、上傳、脫敏和回呼鏈路。",
        "Summarizes Cookies and Storage cache, upload, masking, and "
        "callbacks.");
  }
  if (tabName == "diagnosticTabEnvironment") {
    return LocalizedCopy(
        "观察环境生命周期，聚合打开、关闭和状态回调。",
        "觀察環境生命週期，彙總開啟、關閉和狀態回呼。",
        "Observes environment lifecycle callbacks for open, close, and state.");
  }
  if (tabName == "diagnosticTabEnvCommand") {
    return LocalizedCopy(
        "对正在运行且 CDP 就绪的环境发送单条 CDP method/params 指令。",
        "對正在執行且 CDP 就緒的環境送出單條 CDP method/params 指令。",
        "Sends one CDP method/params command to a running CDP-ready "
        "environment.");
  }
  if (tabName == "diagnosticTabEnvOpen") {
    return LocalizedCopy("验证 browser/open 请求参数、任务受理和打开成功回调。",
                         "驗證 browser/open 請求參數、任務受理和開啟成功回呼。",
                         "Validates browser/open parameters, task acceptance, "
                         "and success callbacks.");
  }
  if (tabName == "diagnosticTabEnvClose") {
    return LocalizedCopy(
        "验证 browser/close 请求参数、关闭任务和资源释放回调。",
        "驗證 browser/close 請求參數、關閉任務和資源釋放回呼。",
        "Validates browser/close parameters, close tasks, and release "
        "callbacks.");
  }
  if (tabName == "diagnosticTabEnvCreate") {
    return LocalizedCopy("填写后端环境创建参数，生成并执行 EnvCreate 请求。",
                         "填寫後端環境建立參數，產生並執行 EnvCreate 請求。",
                         "Builds and runs an EnvCreate request from backend "
                         "environment parameters.");
  }
  if (tabName == "diagnosticTabEnvGetInfo") {
    return LocalizedCopy(
        "请求 getEnvInfo 环境信息，并返回后端原始 JSON。",
        "請求 getEnvInfo 環境資訊，並返回後端原始 JSON。",
        "Requests getEnvInfo details and returns the raw backend JSON.");
  }
  if (tabName == "diagnosticTabToken") {
    return LocalizedCopy("验证 userSig 更新、异步结果和后续请求可用性。",
                         "驗證 userSig 更新、非同步結果和後續請求可用性。",
                         "Validates userSig refresh, async result, and later "
                         "request availability.");
  }
  if (tabName == "diagnosticTabSdkInfo") {
    return LocalizedCopy(
        "读取 SDK 初始化、版本、路径和运行态摘要。",
        "讀取 SDK 初始化、版本、路徑和執行態摘要。",
        "Reads SDK initialization, version, paths, and runtime summary.");
  }
  if (tabName == "diagnosticTabBrowserInfo") {
    return LocalizedCopy("读取浏览器内核、安装状态、环境进程和启动依赖摘要。",
                         "讀取瀏覽器核心、安裝狀態、環境行程和啟動依賴摘要。",
                         "Reads browser engine, install state, environment "
                         "process, and launch dependencies.");
  }
  if (tabName == "diagnosticTabBrowserInstall") {
    return LocalizedCopy(
        "根据 SDK 初始化返回的 brwSupportedMajors 选择并安装一款或多款浏览器内核。",
        "根據 SDK 初始化回傳的 brwSupportedMajors 選擇並安裝一款或多款瀏覽器核心。",
        "Installs one or more browser engines selected from "
        "brwSupportedMajors returned by SDK init.");
  }
  return LocalizedCopy(
      "选择左侧诊断项查看对应面板。", "選擇左側診斷項查看對應面板。",
      "Select a diagnostic item on the left to view its panel.");
}

std::string CurrentTimeText() {
  return wxui::WxStringToUtf8(wxDateTime::Now().FormatISOTime());
}

bool ReadObjectInt(const rapidjson::Value &object, const char *name, int *out) {
  if (!object.IsObject() || !name || !out)
    return false;
  const auto it = object.FindMember(name);
  if (it == object.MemberEnd())
    return false;
  if (it->value.IsInt()) {
    *out = it->value.GetInt();
    return true;
  }
  if (it->value.IsUint() &&
      it->value.GetUint() <=
          static_cast<unsigned>(std::numeric_limits<int>::max())) {
    *out = static_cast<int>(it->value.GetUint());
    return true;
  }
  return false;
}

std::string ReadObjectString(const rapidjson::Value &object, const char *name) {
  if (!object.IsObject() || !name)
    return {};
  const auto it = object.FindMember(name);
  if (it == object.MemberEnd())
    return {};
  if (it->value.IsString())
    return {it->value.GetString(), it->value.GetStringLength()};
  if (it->value.IsInt())
    return std::to_string(it->value.GetInt());
  if (it->value.IsUint())
    return std::to_string(it->value.GetUint());
  if (it->value.IsInt64())
    return std::to_string(it->value.GetInt64());
  if (it->value.IsUint64())
    return std::to_string(it->value.GetUint64());
  if (it->value.IsBool())
    return it->value.GetBool() ? "true" : "false";
  return {};
}

bool ReadNestedObjectInt(const rapidjson::Value &object, const char *objectName,
                         const char *name, int *out) {
  if (!object.IsObject() || !objectName || !name || !out)
    return false;
  const auto it = object.FindMember(objectName);
  if (it == object.MemberEnd() || !it->value.IsObject())
    return false;
  return ReadObjectInt(it->value, name, out);
}

const char *SdkLogSourceName(sdk_log_type_t type) {
  switch (type) {
  case SDK_LOG_TYPE_LOCAL:
    return "SDK 本地日志";
  case SDK_LOG_TYPE_SERVER:
    return "SDK 上报日志";
  default:
    return "SDK 日志";
  }
}

bool ContainsAsciiToken(const std::string &text, const std::string &token) {
  std::size_t pos = 0;
  while ((pos = text.find(token, pos)) != std::string::npos) {
    const bool leftOk =
        pos == 0 || !std::isalnum(static_cast<unsigned char>(text[pos - 1]));
    const std::size_t right = pos + token.size();
    const bool rightOk = right >= text.size() ||
                         !std::isalnum(static_cast<unsigned char>(text[right]));
    if (leftOk && rightOk)
      return true;
    pos = right;
  }
  return false;
}

int ParseBrowserStatusNumber(const std::string &text) {
  return stl::Utils::StringToInteger<int>(text, -1);
}

bool BrowserStatusLooksOpening(int status, const std::string &statusName,
                               int progress) {
  if (status == kBrowserStatusStarting || status == kBrowserStatusDownloading ||
      status == kBrowserStatusPreparing) {
    return true;
  }
  if ((status == kBrowserStatusUnknown || status < 0) && progress >= 0 &&
      progress < 100) {
    return true;
  }
  const std::string lower = ToLowerAscii(statusName);
  return lower.find("starting") != std::string::npos ||
         lower.find("downloading") != std::string::npos ||
         lower.find("preparing") != std::string::npos ||
         lower.find("opening") != std::string::npos ||
         statusName.find("打开中") != std::string::npos;
}

bool BrowserStatusLooksClosing(int status, const std::string &statusName) {
  if (status == kBrowserStatusStopping)
    return true;
  const std::string lower = ToLowerAscii(statusName);
  return lower.find("stopping") != std::string::npos ||
         lower.find("closing") != std::string::npos ||
         statusName.find("关闭中") != std::string::npos;
}

bool BrowserStatusLooksRunning(int status, const std::string &statusName) {
  if (status == kBrowserStatusStarted)
    return true;
  const std::string lower = ToLowerAscii(statusName);
  return lower.find("started") != std::string::npos ||
         lower.find("running") != std::string::npos ||
         lower.find("opened") != std::string::npos ||
         ContainsAsciiToken(lower, "open") ||
         statusName.find("运行") != std::string::npos ||
         statusName.find("已打开") != std::string::npos;
}

std::string EnvironmentActionProgressText(const char *label, int progress) {
  if (progress < 0)
    return label ? std::string(label) : std::string{};
  const int pct = std::clamp(progress, 0, 100);
  const int filled = pct / 12;
  std::string bar;
  bar.reserve(8);
  for (int i = 0; i < 8; ++i) {
    bar.push_back(i < filled ? '#' : '-');
  }
  std::ostringstream out;
  out << (label ? label : "") << ' ' << pct << "% [" << bar << ']';
  return out.str();
}

std::string EnvironmentProgressFillColor(int progress) {
  const int percent = std::clamp(progress, 0, 100);
  const auto mix = [percent](int from, int to) {
    return from + ((to - from) * percent) / 100;
  };

  std::ostringstream out;
  out << "#FF" << std::uppercase << std::hex << std::setfill('0')
      << std::setw(2) << mix(0x15, 0x22) << std::setw(2)
      << mix(0x80, 0xC5) << std::setw(2) << mix(0x3D, 0x5E);
  return out.str();
}

std::shared_ptr<wxui::Label> MakeEnvironmentListCellLabel(
    const std::string &text) {
  auto label = std::make_shared<wxui::Label>();
  label->SetText(text);
  label->SetAttribute("textcolor", "#FFFFFFFF");
  label->SetAttribute("textpadding", "10,0,4,0");
  label->SetAttribute("align", "left");
  label->SetAttribute("valign", "center");
  label->SetAttribute("mouse", "false");
  return label;
}

std::shared_ptr<wxui::Button> MakeEnvironmentListActionButton(
    const std::string &text, bool closeAction) {
  auto button = std::make_shared<wxui::Button>();
  button->SetFixedWidth(72);
  button->SetFixedHeight(22);
  button->SetText(text);
  button->SetAttribute("textcolor", "#FFFFFFFF");
  button->SetAttribute("bkcolor", closeAction ? "#FF4A2727" : "#FF8A2A00");
  button->SetAttribute("bordercolor", closeAction ? "#FF6B3030" : "#FF6F2100");
  button->SetAttribute("bordersize", "1");
  button->SetAttribute("borderround", "0,0");
  button->SetAttribute("align", "center");
  button->SetAttribute("valign", "center");
  return button;
}

std::shared_ptr<wxui::HorizontalLayout> MakeEnvironmentListButtonCell(
    const std::shared_ptr<wxui::Button> &button) {
  auto cell = std::make_shared<wxui::HorizontalLayout>();
  cell->SetAttribute("inset", "10,4,0,4");
  cell->SetAttribute("childpadding", "0");
  cell->SetAttribute("bkcolor", "#00000000");
  if (button) {
    cell->Add(button);
  }
  return cell;
}

std::shared_ptr<wxui::Option> MakeEnvironmentListCheckbox(bool selected,
                                                          bool enabled) {
  auto option = std::make_shared<wxui::Option>();
  option->SetFixedWidth(24);
  option->SetFixedHeight(22);
  option->SetAttribute("optionstyle", "checkbox");
  option->SetAttribute("cancelselected", "true");
  option->SetAttribute("selected", selected ? "true" : "false");
  option->SetAttribute("textcolor", "#FFE7ECEF");
  option->SetAttribute("disabledtextcolor", "#FF6B7280");
  option->SetAttribute("selectedtextcolor", "#FFFFFFFF");
  option->SetAttribute("selectedbkcolor", "#FF8A2A00");
  option->SetAttribute("bordercolor", "#FF64748B");
  option->SetEnabled(enabled);
  return option;
}

std::shared_ptr<wxui::HorizontalLayout> MakeEnvironmentListCheckboxCell(
    const std::shared_ptr<wxui::Option> &option) {
  auto cell = std::make_shared<wxui::HorizontalLayout>();
  cell->SetAttribute("inset", "30,4,0,4");
  cell->SetAttribute("childpadding", "0");
  cell->SetAttribute("bkcolor", "#00000000");
  if (option) {
    cell->Add(option);
  }
  return cell;
}

std::shared_ptr<wxui::HorizontalLayout> MakeEnvironmentListProgressCell(
    const std::string &, int progress) {
  const int percent = progress < 0 ? 0 : std::clamp(progress, 0, 100);
  auto cell = std::make_shared<wxui::HorizontalLayout>();
  cell->SetAttribute("inset", "10,5,10,5");
  cell->SetAttribute("childpadding", "8");
  cell->SetAttribute("bkcolor", "#00000000");
  cell->SetAttribute("mouse", "false");

  auto progressBar = std::make_shared<wxui::Progress>();
  progressBar->SetFixedWidth(150);
  progressBar->SetFixedHeight(18);
  progressBar->SetAttribute("bkcolor", "#FF0F1F18");
  progressBar->SetAttribute("textcolor",
                            EnvironmentProgressFillColor(percent));
  progressBar->SetAttribute("textcolor1", "#FF86EFAC");
  progressBar->SetAttribute("bordercolor", "#FF14532D");
  progressBar->SetAttribute("bordersize", "1");
  progressBar->SetAttribute("mouse", "false");
  progressBar->SetValue(percent);
  cell->Add(progressBar);

  auto percentLabel = std::make_shared<wxui::Label>();
  percentLabel->SetFixedWidth(44);
  percentLabel->SetFixedHeight(18);
  percentLabel->SetText(Format("{}%", percent).Utf8());
  percentLabel->SetAttribute("textcolor", "#FFBBF7D0");
  percentLabel->SetAttribute("align", "right");
  percentLabel->SetAttribute("valign", "center");
  percentLabel->SetAttribute("mouse", "false");
  cell->Add(percentLabel);

  return cell;
}

JsonLogLevel DetectTextLogLevel(const std::string &text) {
  const std::string lower = ToLowerAscii(text);
  if (lower.find("fatal") != std::string::npos ||
      lower.find("panic") != std::string::npos ||
      lower.find("[error]") != std::string::npos ||
      lower.find(" error") != std::string::npos ||
      lower.find("failed") != std::string::npos ||
      lower.find("exception") != std::string::npos) {
    return JsonLogLevel::Error;
  }
  if (lower.find("[warn]") != std::string::npos ||
      lower.find(" warn") != std::string::npos ||
      lower.find("warning") != std::string::npos) {
    return JsonLogLevel::Warn;
  }
  if (lower.find("success") != std::string::npos ||
      lower.find("succeeded") != std::string::npos ||
      lower.find("\"ok\":true") != std::string::npos ||
      lower.find("code: 0") != std::string::npos ||
      ContainsAsciiToken(lower, "ok")) {
    return JsonLogLevel::Success;
  }
  return JsonLogLevel::Info;
}

JsonLogLevel DetectSdkLogLevel(const BroSDK::LogEvent &event) {
  const std::string payload = event.data.Utf8();
  if (event.type == SDK_LOG_TYPE_SERVER) {
    rapidjson::Document doc;
	    if (!payload.empty() &&
	        !doc.Parse(payload.data(), payload.size()).HasParseError() &&
	        doc.IsObject()) {
      const std::string levelText = ReadObjectString(doc, "level");
      wxString levelLower = wxui::Utf8ToWxString(levelText);
      levelLower.MakeLower();
      if (levelLower == "error" || levelLower == "fatal" ||
          levelLower == "panic")
        return JsonLogLevel::Error;
      if (levelLower == "warn" || levelLower == "warning")
        return JsonLogLevel::Warn;
      if (levelLower == "success")
        return JsonLogLevel::Success;

	      int level = 1;
	      if (ReadObjectInt(doc, "level", &level)) {
	        if (level >= 3)
          return JsonLogLevel::Error;
        if (level == 2)
          return JsonLogLevel::Warn;
	      }
	      int code = 0;
	      if (ReadObjectInt(doc, "code", &code) ||
	          ReadNestedObjectInt(doc, "code", "value", &code)) {
	        if (BroSDK::IsErrorCode(code))
	          return JsonLogLevel::Error;
        if (BroSDK::IsWarnCode(code))
          return JsonLogLevel::Warn;
        if (BroSDK::IsOkCode(code))
          return JsonLogLevel::Success;
      }
    }
  }
  return DetectTextLogLevel(payload);
}

std::string FormatSdkLogText(const BroSDK::LogEvent &event) {
  const std::string payload = event.data.Utf8();
  if (event.type == SDK_LOG_TYPE_SERVER)
    return payload;

  return Format("== {} ==\n{}", StringFromUtf8(SdkLogSourceName(event.type)),
                StringFromUtf8(payload))
      .Utf8();
}

std::string GetEditValueUtf8(wxui::UIManager *uiMgr, const std::string &name) {
  if (!uiMgr)
    return {};
  auto *edit = dynamic_cast<wxui::Edit *>(uiMgr->FindControl(name));
  return edit ? TrimUtf8(edit->GetValueUtf8()) : std::string{};
}

void SetEditValueUtf8(wxui::UIManager *uiMgr, const std::string &name,
                      const std::string &value) {
  if (!uiMgr)
    return;
  if (auto *edit = dynamic_cast<wxui::Edit *>(uiMgr->FindControl(name))) {
    edit->SetValue(std::string_view(value));
  }
}

std::string GetComboValueUtf8(wxui::UIManager *uiMgr, const std::string &name) {
  if (!uiMgr)
    return {};
  auto *combo = dynamic_cast<wxui::Combo *>(uiMgr->FindControl(name));
  return combo ? TrimUtf8(combo->GetSelectedTextUtf8()) : std::string{};
}

void SetComboValueUtf8(wxui::UIManager *uiMgr, const std::string &name,
                       const std::string &value) {
  if (!uiMgr)
    return;
  auto *combo = dynamic_cast<wxui::Combo *>(uiMgr->FindControl(name));
  if (!combo)
    return;
  const std::string wanted = TrimUtf8(value);
  for (int i = 0; i < combo->GetItemCount(); ++i) {
    if (TrimUtf8(combo->GetItemTextUtf8(i)) == wanted) {
      combo->SetSelection(i);
      return;
    }
  }
  const std::string lowerWanted = ToLowerAscii(wanted);
  for (int i = 0; i < combo->GetItemCount(); ++i) {
    if (ToLowerAscii(TrimUtf8(combo->GetItemTextUtf8(i))) == lowerWanted) {
      combo->SetSelection(i);
      return;
    }
  }
}

std::string GetRichEditValueUtf8(wxui::UIManager *uiMgr,
                                 const std::string &name) {
  if (!uiMgr)
    return {};
  auto *edit = dynamic_cast<wxui::RichEdit *>(uiMgr->FindControl(name));
  return edit ? TrimUtf8(edit->GetValueUtf8()) : std::string{};
}

void SetRichEditValueUtf8(wxui::UIManager *uiMgr, const std::string &name,
                          const std::string &value) {
  if (!uiMgr)
    return;
  if (auto *edit = dynamic_cast<wxui::RichEdit *>(uiMgr->FindControl(name))) {
    edit->SetValue(std::string_view(value));
  }
}

int GetEditIntValue(wxui::UIManager *uiMgr, const std::string &name,
                    int fallback) {
  const std::string text = GetEditValueUtf8(uiMgr, name);
  if (text.empty())
    return fallback;
  char *end = nullptr;
  errno = 0;
  const long value = std::strtol(text.c_str(), &end, 10);
  if (errno != 0 || end == text.c_str() || (end && *end != '\0')) {
    return fallback;
  }
  return static_cast<int>(value);
}

std::string ForcedEnvCreateKernelVersion(const std::string &kernel) {
  const std::string lower = ToLowerAscii(TrimUtf8(kernel));
  if (lower == "chromium")
    return "122";
  if (lower == "broium")
    return "138";
  return {};
}

std::string GetEnvCreateKernelValue(wxui::UIManager *uiMgr) {
  std::string kernel = GetComboValueUtf8(uiMgr, "diagEnvCreateKernel");
  if (kernel.empty()) {
    kernel = GetEditValueUtf8(uiMgr, "diagEnvCreateKernel");
  }
  return kernel;
}

void ApplyEnvCreateKernelVersionRules(wxui::UIManager *uiMgr) {
  if (!uiMgr)
    return;
  auto *versionEdit = uiMgr->FindControl("diagEnvCreateKernelVersion");
  if (!versionEdit)
    return;
  auto *edit = dynamic_cast<wxui::Edit *>(versionEdit);

  const std::string forcedVersion =
      ForcedEnvCreateKernelVersion(GetEnvCreateKernelValue(uiMgr));
  if (!forcedVersion.empty()) {
    SetEditValueUtf8(uiMgr, "diagEnvCreateKernelVersion", forcedVersion);
    if (edit) {
      edit->SetReadOnly(true);
    }
    versionEdit->SetAttribute("enabled", "false");
    return;
  }
  versionEdit->SetAttribute("enabled", "true");
  if (edit) {
    edit->SetReadOnly(false);
  }
}

std::vector<std::string> SplitCreateLanguages(const std::string &text) {
  std::vector<std::string> values;
  std::string token;
  auto flush = [&] {
    token = TrimUtf8(std::move(token));
    if (!token.empty())
      values.push_back(token);
    token.clear();
  };
  for (char ch : text) {
    if (ch == ',' || ch == ';' || ch == ' ' || ch == '\t' || ch == '\n' ||
        ch == '\r') {
      flush();
    } else {
      token.push_back(ch);
    }
  }
  flush();
  return values;
}

std::vector<std::string> SplitTextList(const std::string &text) {
  std::vector<std::string> values;
  std::string token;
  auto flush = [&] {
    token = TrimUtf8(std::move(token));
    if (!token.empty())
      values.push_back(token);
    token.clear();
  };
  for (char ch : text) {
    if (ch == ',' || ch == ';' || ch == '\n' || ch == '\r') {
      flush();
    } else {
      token.push_back(ch);
    }
  }
  flush();
  return values;
}

bool PatchEnvironmentPayloadEnvId(const std::string &action,
                                  const std::string &envId, std::string *json,
                                  std::string *errorMessage) {
  if (envId.empty() || !json)
    return true;

  rapidjson::Document doc;
  if (!ParseJsonDocument(*json, doc) || !doc.IsObject()) {
    if (errorMessage)
      *errorMessage = "请求 JSON 解析失败，请检查格式。";
    return false;
  }
  auto &allocator = doc.GetAllocator();

  if (action == "diag-env-open") {
    if (!doc.HasMember("envs") || !doc["envs"].IsArray() ||
        doc["envs"].Empty()) {
      rapidjson::Value env(rapidjson::kObjectType);
      AddStringMember(env, "envId", envId, allocator);
      rapidjson::Value envs(rapidjson::kArrayType);
      envs.PushBack(env, allocator);
      if (doc.HasMember("envs"))
        doc.RemoveMember("envs");
      doc.AddMember("envs", envs, allocator);
    } else if (doc["envs"][0].IsObject()) {
      AddEnvIdMember(doc["envs"][0], "envId", envId, false, allocator);
    }
  } else if (action == "diag-env-close" || action == "diag-env-cleanup") {
    rapidjson::Value envs(rapidjson::kArrayType);
    envs.PushBack(
        rapidjson::Value(envId.c_str(),
                         static_cast<rapidjson::SizeType>(envId.size()),
                         allocator),
        allocator);
    if (doc.HasMember("envs"))
      doc.RemoveMember("envs");
    doc.AddMember("envs", envs, allocator);
  } else if (action == "diag-env-destroy") {
    AddEnvIdMember(doc, "envId", envId, false, allocator);
  } else if (action == "diag-env-update") {
    AddEnvIdMember(doc, "envId", envId, false, allocator);
  } else if (action == "diag-env-getinfo") {
    AddEnvIdMember(doc, "envId", envId, true, allocator);
  }

  *json = JsonToString(doc, true);
  return true;
}

std::string BuildEnvCreateRequestJsonFromUi(wxui::UIManager *uiMgr) {
  if (!uiMgr)
    return BuildEnvCreateRequestJson();

  const std::string defaults = BuildEnvCreateRequestJson();
  rapidjson::Document doc;
  if (doc.Parse(defaults.data(), defaults.size()).HasParseError() ||
      !doc.IsObject()) {
    doc.SetObject();
  }
  auto &allocator = doc.GetAllocator();

  auto hasControl = [uiMgr](const char *name) {
    return uiMgr->FindControl(name) != nullptr;
  };
  auto setRootCombo = [&](const char *member, const char *control) {
    if (hasControl(control)) {
      SetStringMember(doc, member, GetComboValueUtf8(uiMgr, control),
                      allocator);
    }
  };
  auto setRootEdit = [&](const char *member, const char *control) {
    if (hasControl(control)) {
      SetStringMember(doc, member, GetEditValueUtf8(uiMgr, control),
                      allocator);
    }
  };

  setRootCombo("topic", "diagEnvCreateTopic");
  setRootEdit("envName", "diagEnvCreateName");
  setRootEdit("remark", "diagEnvCreateRemark");
  setRootEdit("customerId", "diagEnvCreateCustomerId");
  setRootEdit("proxy", "diagEnvCreateProxy");
  setRootEdit("bridgeProxy", "diagEnvCreateBridgeProxy");
  if (uiMgr->FindControl("diagEnvCreateRegion")) {
    SetStringMember(doc, "region",
                    GetEditValueUtf8(uiMgr, "diagEnvCreateRegion"),
                    allocator);
  }
  if (uiMgr->FindControl("diagEnvCreateIpChannel")) {
    SetStringMember(doc, "ipChannel",
                    GetEditValueUtf8(uiMgr, "diagEnvCreateIpChannel"),
                    allocator);
  }

  if (!doc.HasMember("finger") || !doc["finger"].IsObject()) {
    if (doc.HasMember("finger")) {
      doc.RemoveMember("finger");
    }
    doc.AddMember("finger", rapidjson::Value(rapidjson::kObjectType),
                  allocator);
  }
  rapidjson::Value &finger = doc["finger"];
  auto setFingerEdit = [&](const char *member, const char *control) {
    if (hasControl(control)) {
      SetStringMember(finger, member, GetEditValueUtf8(uiMgr, control),
                      allocator);
    }
  };

  setFingerEdit("system", "diagEnvCreateSystem");
  std::string kernel;
  if (hasControl("diagEnvCreateKernel")) {
    kernel = GetEnvCreateKernelValue(uiMgr);
    SetStringMember(finger, "kernel", kernel, allocator);
  }
  std::string kernelVersion = ForcedEnvCreateKernelVersion(kernel);
  if (kernelVersion.empty() && hasControl("diagEnvCreateKernelVersion")) {
    kernelVersion = GetEditValueUtf8(uiMgr, "diagEnvCreateKernelVersion");
  }
  if (!kernelVersion.empty() || hasControl("diagEnvCreateKernelVersion")) {
    SetStringMember(finger, "kernelVersion", kernelVersion, allocator);
  }
  setFingerEdit("uaVersion", "diagEnvCreateUaVersion");
  setFingerEdit("zone", "diagEnvCreateZone");

  if (hasControl("diagEnvCreateLanguage")) {
    rapidjson::Value languages(rapidjson::kArrayType);
    for (const auto &language : SplitCreateLanguages(
             GetEditValueUtf8(uiMgr, "diagEnvCreateLanguage"))) {
      languages.PushBack(
          rapidjson::Value(language.c_str(),
                           static_cast<rapidjson::SizeType>(language.size()),
                           allocator),
          allocator);
    }
    if (finger.HasMember("language")) {
      finger.RemoveMember("language");
    }
    finger.AddMember("language", languages, allocator);
  }
  if (uiMgr->FindControl("diagEnvCreateWebRtc")) {
    SetIntMember(finger, "webRTC",
                 GetEditIntValue(uiMgr, "diagEnvCreateWebRtc", 5), allocator);
  }
  if (uiMgr->FindControl("diagEnvCreateCanvas")) {
    SetIntMember(finger, "canvas",
                 GetEditIntValue(uiMgr, "diagEnvCreateCanvas", 4), allocator);
  }
  if (uiMgr->FindControl("diagEnvCreateWebGl")) {
    SetIntMember(finger, "webGl",
                 GetEditIntValue(uiMgr, "diagEnvCreateWebGl", 1), allocator);
  }

  return JsonToString(doc, true);
}

void ApplyEnvCreateRequestJsonToUi(wxui::UIManager *uiMgr,
                                   const std::string &json) {
  if (!uiMgr || TrimUtf8(json).empty())
    return;

  rapidjson::Document doc;
  if (!ParseJsonDocument(json, doc) || !doc.IsObject())
    return;

  auto readRoot = [&doc](const char *name) {
    const auto it = doc.FindMember(name);
    return it == doc.MemberEnd() ? std::string{} : JsonScalarToString(it->value);
  };
  auto readFinger = [&doc](const char *name) {
    const auto finger = doc.FindMember("finger");
    if (finger == doc.MemberEnd() || !finger->value.IsObject())
      return std::string{};
    const auto it = finger->value.FindMember(name);
    return it == finger->value.MemberEnd() ? std::string{}
                                           : JsonScalarToString(it->value);
  };

  SetComboValueUtf8(uiMgr, "diagEnvCreateTopic", readRoot("topic"));
  SetEditValueUtf8(uiMgr, "diagEnvCreateName", readRoot("envName"));
  SetEditValueUtf8(uiMgr, "diagEnvCreateRemark", readRoot("remark"));
  SetEditValueUtf8(uiMgr, "diagEnvCreateCustomerId", readRoot("customerId"));
  SetEditValueUtf8(uiMgr, "diagEnvCreateProxy", readRoot("proxy"));
  SetEditValueUtf8(uiMgr, "diagEnvCreateBridgeProxy", readRoot("bridgeProxy"));
  SetEditValueUtf8(uiMgr, "diagEnvCreateRegion", readRoot("region"));
  SetEditValueUtf8(uiMgr, "diagEnvCreateIpChannel", readRoot("ipChannel"));
  SetEditValueUtf8(uiMgr, "diagEnvCreateSystem", readFinger("system"));
  SetComboValueUtf8(uiMgr, "diagEnvCreateKernel", readFinger("kernel"));
  SetEditValueUtf8(uiMgr, "diagEnvCreateKernel", readFinger("kernel"));
  SetEditValueUtf8(uiMgr, "diagEnvCreateKernelVersion",
                   readFinger("kernelVersion"));
  ApplyEnvCreateKernelVersionRules(uiMgr);
  SetEditValueUtf8(uiMgr, "diagEnvCreateUaVersion", readFinger("uaVersion"));
  SetEditValueUtf8(uiMgr, "diagEnvCreateZone", readFinger("zone"));
  SetEditValueUtf8(uiMgr, "diagEnvCreateWebRtc", readFinger("webRTC"));
  SetEditValueUtf8(uiMgr, "diagEnvCreateCanvas", readFinger("canvas"));
  SetEditValueUtf8(uiMgr, "diagEnvCreateWebGl", readFinger("webGl"));

  std::string languageText;
  const auto finger = doc.FindMember("finger");
  if (finger != doc.MemberEnd() && finger->value.IsObject()) {
    const auto language = finger->value.FindMember("language");
    if (language != finger->value.MemberEnd()) {
      if (language->value.IsArray()) {
        for (const auto &item : language->value.GetArray()) {
          const std::string value = JsonScalarToString(item);
          if (value.empty())
            continue;
          if (!languageText.empty())
            languageText += ",";
          languageText += value;
        }
      } else {
        languageText = JsonScalarToString(language->value);
      }
    }
  }
  SetEditValueUtf8(uiMgr, "diagEnvCreateLanguage", languageText);
  SetRichEditValueUtf8(uiMgr, "diagEnvCreateJson",
                       BuildEnvCreateRequestJsonFromUi(uiMgr));
}

wxui::FrameSpec FrameShellSpec(wxui::FrameSpec spec) {
  spec.menus.clear();
  if (!kUseNativeFrameStatusBar) {
    spec.statusBar.enabled = false;
  }
  return spec;
}

struct EnvironmentRow {
  std::string envId;
  std::string name;
  std::string status;
  std::string kernel;
  std::string kernelVersion;
  std::string topic;
  std::string proxy;
  std::string bridgeProxy;
  std::string customer;
  std::string serial;
  std::string createdAt;
  std::string updatedAt;
  std::string rawJson;
};

struct EnvironmentParameterValues {
  std::string dialogTitle;
  std::string dialogHint;
  std::string statusText;
  std::string applyText;
  std::string jsonLabel;
  std::string envId;
  std::string name;
  std::string status;
  std::string updatedAt;
  std::string url;
  std::string token;
  std::string requestJson;
  std::string updateSerial;
  std::string updateRemark;
  bool hasUpdateRemark = false;
  std::string updateEnvName;
  std::string updateCustomerId;
  std::string updateProxy;
  std::string updateBridgeProxy;
  std::string updateKernel;
  std::string updateKernelVersion;
  bool updateRequestControls = false;
  bool requestJsonReadOnly = false;
  bool viewOnly = false;
  bool hideUrl = false;
};

wxui::DialogSpec MakeEnvironmentParameterDialogSpec() {
  wxui::DialogSpec spec;
  spec.name = "environmentParameters";
  spec.title = LocalizedCopy("编辑环境参数", "編輯環境參數",
                             "Edit Environment Parameters");
  spec.xml = "environment_params.xml";
  spec.size = wxSize(760, 560);
  spec.center = false;
  return spec;
}

class EnvironmentParameterDialog final : public wxui::Dialog {
public:
  EnvironmentParameterDialog(wxWindow *parent,
                             EnvironmentParameterValues values)
      : wxui::Dialog(parent, MakeEnvironmentParameterDialogSpec(), wxID_ANY,
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
        values_(std::move(values)) {
    ResourceBundle::ApplyAppIcon(this);
    FontManager::ApplyToWindow(this);
    BuildLayout();
    CentreOnParent();
  }

  [[nodiscard]] const EnvironmentParameterValues &values() const {
    return values_;
  }

private:
  void BuildLayout() {
    mgr_ = EnsureUiManager();

    std::string contentError;
    if (!wxui::LoadUiContent(mgr_, ResourceBundle::ResourceRoot(),
                             ResourceBundle::LoadBinary,
                             "environment_params.xml", &contentError)) {
      wxLogError("EnvironmentParameterDialog: %s", contentError.c_str());
    }
    FontManager::ApplyToWindow(mgr_);

    if (values_.updateRequestControls) {
      values_.requestJsonReadOnly = true;
      values_.hideUrl = true;
      InitializeUpdateFieldsFromRequest();
    }

    const std::string title =
        values_.dialogTitle.empty()
            ? LocalizedCopy("同步环境诊断参数", "同步環境診斷參數",
                            "Sync Environment Diagnostic Parameters")
            : values_.dialogTitle;
    SetTitle(wxui::Utf8ToWxString(title));
    SetText("envParamTitle", title);
    SetText("envParamHint",
            values_.dialogHint.empty()
                ? LocalizedCopy("双击环境列表项后，可把环境 ID "
                                "和本次调用参数同步到模块诊断面板。",
                                "雙擊環境清單項後，可把環境 ID "
                                "和本次呼叫參數同步到模組診斷面板。",
                                "Double-clicked environment values can be "
                                "applied to the diagnostics panel.")
                : values_.dialogHint);
    SetText("envParamNameLabel", LocalizedCopy("名称", "名稱", "Name"));
    SetText("envParamStatusLabel", LocalizedCopy("状态", "狀態", "Status"));
    SetText("envParamUpdatedAtLabel",
            LocalizedCopy("更新时间", "更新時間", "Updated At"));
    SetText("envParamEnvIdLabel", "envId");
    SetText("envParamUrlLabel", "URL");
    SetText("envParamSerialLabel", "serial");
    SetText("envParamRemarkLabel", "remark");
    SetText("envParamCustomerIdLabel", "customerId");
    SetText("envParamProxyLabel", "proxy");
    SetText("envParamBridgeProxyLabel", "bridgeProxy");
    SetText("envParamKernelLabel", "kernel");
    SetText("envParamKernelVersionLabel", "kernelVersion");
    if (values_.updateRequestControls) {
      SetText("envParamNameLabel", "envName");
    }
    SetText("envParamJsonLabel",
            values_.jsonLabel.empty()
                ? LocalizedCopy("请求 JSON", "請求 JSON", "Request JSON")
                : values_.jsonLabel);
    SetText("btnEnvParamCancel", LocalizedCopy("取消", "取消", "Cancel"));
    SetText("btnEnvParamApply",
            values_.applyText.empty()
                ? LocalizedCopy("应用参数", "套用參數", "Apply")
                : values_.applyText);

    SetEditValueUtf8(mgr_, "envParamEnvId", values_.envId);
    SetEditValueUtf8(mgr_, "envParamName",
                     values_.updateRequestControls ? values_.updateEnvName
                                                   : values_.name);
    SetEditValueUtf8(mgr_, "envParamStatus", values_.status);
    SetEditValueUtf8(mgr_, "envParamUpdatedAt", values_.updatedAt);
    SetEditValueUtf8(mgr_, "envParamUrl", values_.url);
    SetEditValueUtf8(mgr_, "envParamToken", values_.token);
    SetEditValueUtf8(mgr_, "envParamSerial", values_.updateSerial);
    SetEditValueUtf8(mgr_, "envParamRemark", values_.updateRemark);
    SetEditValueUtf8(mgr_, "envParamCustomerId", values_.updateCustomerId);
    SetEditValueUtf8(mgr_, "envParamProxy", values_.updateProxy);
    SetEditValueUtf8(mgr_, "envParamBridgeProxy", values_.updateBridgeProxy);
    SetEditValueUtf8(mgr_, "envParamKernel", values_.updateKernel);
    SetEditValueUtf8(mgr_, "envParamKernelVersion",
                     values_.updateKernelVersion);
    SetRichEditValueUtf8(mgr_, "envParamRequestJson", values_.requestJson);

    if (!values_.updateRequestControls) {
      SetReadOnly("envParamName");
    }
    SetReadOnly("envParamStatus");
    SetReadOnly("envParamUpdatedAt");
    SetReadOnly("envParamKernel");
    SetReadOnly("envParamKernelVersion");
    if (values_.viewOnly || values_.updateRequestControls) {
      SetReadOnly("envParamEnvId");
    }
    if (values_.viewOnly) {
      SetReadOnly("envParamUrl");
      SetVisible("btnEnvParamCancel", false);
    }
    if (values_.updateRequestControls) {
      const bool showStatus = !TrimUtf8(values_.status).empty();
      const bool showUpdatedAt = !TrimUtf8(values_.updatedAt).empty();
      SetVisible("envParamStatusLabel", showStatus);
      SetVisible("envParamStatus", showStatus);
      SetVisible("envParamUpdatedAtRow", showUpdatedAt);
    }
    if (values_.hideUrl) {
      SetVisible("envParamUrlRow", false);
    }
    SetVisible("envParamSerialRow", values_.updateRequestControls);
    SetVisible("envParamRemarkRow", values_.updateRequestControls);
    SetVisible("envParamProxyRow", values_.updateRequestControls);
    SetVisible("envParamBridgeProxyRow", values_.updateRequestControls);
    SetVisible("envParamKernelRow", values_.updateRequestControls);
    if (values_.requestJsonReadOnly) {
      SetReadOnly("envParamRequestJson");
    }
    SetStatus(
        values_.statusText.empty()
            ? LocalizedCopy(
                  "确认后会更新模块诊断面板中的 envId、URL 和当前请求 JSON。",
                  "確認後會更新模組診斷面板中的 envId、URL 和目前請求 JSON。",
                  "Apply updates envId, URL, and the current request JSON in "
                  "diagnostics.")
            : values_.statusText);

    BindButton("btnEnvParamCancel", [this] { EndModal(wxID_CANCEL); });
    BindButton("btnEnvParamApply", [this] {
      if (values_.viewOnly) {
        EndModal(wxID_OK);
        return;
      }
      if (CollectValues()) {
        EndModal(wxID_OK);
      }
    });
    BindUpdateFieldChanges();
    if (values_.updateRequestControls) {
      RefreshUpdateRequestJson();
    }

    const wxSize preferredSize =
        values_.updateRequestControls ? wxSize(760, 680) : wxSize(760, 560);
    SetClientSize(mgr_->GetPreferredSize(preferredSize));
    SetMinSize(values_.updateRequestControls ? wxSize(720, 560)
                                             : wxSize(620, 420));
    Layout();
    mgr_->SetSize(GetClientSize());
    mgr_->SendSizeEvent();
  }

  void InitializeUpdateFieldsFromRequest() {
    updateRequestBaseJson_ = values_.requestJson;
    if (TrimUtf8(updateRequestBaseJson_).empty()) {
      updateRequestBaseJson_ = BuildEnvUpdateRequestJson(values_.envId);
    }

    rapidjson::Document doc;
    if (!ParseJsonDocument(updateRequestBaseJson_, doc) || !doc.IsObject()) {
      updateRequestBaseJson_ = BuildEnvUpdateRequestJson(values_.envId);
      doc.Parse(updateRequestBaseJson_.c_str());
    }
    if (!doc.IsObject()) {
      return;
    }

    auto readRootString = [&doc](const char *name) -> std::string {
      const auto it = doc.FindMember(name);
      if (it == doc.MemberEnd()) {
        return {};
      }
      return JsonScalarToString(it->value);
    };
    auto readFingerString = [&doc](const char *name) -> std::string {
      const auto finger = doc.FindMember("finger");
      if (finger == doc.MemberEnd() || !finger->value.IsObject()) {
        return {};
      }
      const auto it = finger->value.FindMember(name);
      return it == finger->value.MemberEnd() ? std::string{}
                                             : JsonScalarToString(it->value);
    };

    if (values_.envId.empty()) {
      values_.envId = readRootString("envId");
    }
    if (values_.updateSerial.empty()) {
      values_.updateSerial = readRootString("serial");
    }
    if (!values_.hasUpdateRemark) {
      values_.updateRemark = readRootString("remark");
      if (values_.updateRemark.empty()) {
        values_.updateRemark = readRootString("remarks");
      }
    }
    if (values_.updateEnvName.empty()) {
      values_.updateEnvName = readRootString("envName");
    }
    if (values_.updateEnvName.empty()) {
      values_.updateEnvName = values_.name;
    }
    if (values_.updateCustomerId.empty()) {
      values_.updateCustomerId = readRootString("customerId");
    }
    if (values_.updateProxy.empty()) {
      values_.updateProxy = readRootString("proxy");
    }
    if (values_.updateBridgeProxy.empty()) {
      values_.updateBridgeProxy = readRootString("bridgeProxy");
    }
    if (values_.updateKernel.empty()) {
      values_.updateKernel = readRootString("kernel");
    }
    if (values_.updateKernel.empty()) {
      values_.updateKernel = readFingerString("kernel");
    }
    if (values_.updateKernelVersion.empty()) {
      values_.updateKernelVersion = readRootString("kernelVersion");
    }
    if (values_.updateKernelVersion.empty()) {
      values_.updateKernelVersion = readFingerString("kernelVersion");
    }
    values_.requestJson = BuildUpdateRequestJsonFromFields(
        values_.updateSerial, values_.updateRemark, values_.updateEnvName,
        values_.updateCustomerId, values_.updateProxy,
        values_.updateBridgeProxy);
  }

  std::string BuildUpdateRequestJsonFromFields(
      const std::string &serial, const std::string &remark,
      const std::string &envName, const std::string &customerId,
      const std::string &proxy, const std::string &bridgeProxy) const {
    rapidjson::Document doc;
    if (!ParseJsonDocument(updateRequestBaseJson_, doc) || !doc.IsObject()) {
      const std::string fallback = BuildEnvUpdateRequestJson(values_.envId);
      if (!ParseJsonDocument(fallback, doc) || !doc.IsObject()) {
        return fallback;
      }
    }

    auto &allocator = doc.GetAllocator();
    SetStringMember(doc, "envId", values_.envId, allocator);
    SetStringMember(doc, "serial", serial, allocator);
    SetStringMember(doc, "remark", remark, allocator);
    SetStringMember(doc, "envName", envName, allocator);
    SetStringMember(doc, "customerId", customerId, allocator);
    SetStringMember(doc, "proxy", proxy, allocator);
    SetStringMember(doc, "bridgeProxy", bridgeProxy, allocator);
    if (!doc.HasMember("finger") || !doc["finger"].IsObject()) {
      if (doc.HasMember("finger")) {
        doc.RemoveMember("finger");
      }
      doc.AddMember("finger", BuildDefaultEnvUpdateFinger(allocator),
                    allocator);
    }
    if (!values_.updateKernel.empty()) {
      SetStringMember(doc["finger"], "kernel", values_.updateKernel,
                      allocator);
    }
    if (!values_.updateKernelVersion.empty()) {
      SetStringMember(doc["finger"], "kernelVersion",
                      values_.updateKernelVersion, allocator);
    }
    return JsonToString(doc, true);
  }

  void CollectUpdateFields() {
    values_.updateEnvName = GetEditValueUtf8(mgr_, "envParamName");
    values_.updateSerial = GetEditValueUtf8(mgr_, "envParamSerial");
    values_.updateRemark = GetEditValueUtf8(mgr_, "envParamRemark");
    values_.hasUpdateRemark = true;
    values_.updateCustomerId = GetEditValueUtf8(mgr_, "envParamCustomerId");
    values_.updateProxy = GetEditValueUtf8(mgr_, "envParamProxy");
    values_.updateBridgeProxy =
        GetEditValueUtf8(mgr_, "envParamBridgeProxy");
    values_.requestJson = BuildUpdateRequestJsonFromFields(
        values_.updateSerial, values_.updateRemark, values_.updateEnvName,
        values_.updateCustomerId, values_.updateProxy,
        values_.updateBridgeProxy);
  }

  void RefreshUpdateRequestJson() {
    if (!values_.updateRequestControls || !mgr_) {
      return;
    }
    CollectUpdateFields();
    SetRichEditValueUtf8(mgr_, "envParamRequestJson", values_.requestJson);
  }

  bool CollectValues() {
    values_.envId = GetEditValueUtf8(mgr_, "envParamEnvId");
    values_.url = GetEditValueUtf8(mgr_, "envParamUrl");
    values_.token = GetEditValueUtf8(mgr_, "envParamToken");
    if (values_.updateRequestControls) {
      CollectUpdateFields();
    } else {
      values_.requestJson = GetRichEditValueUtf8(mgr_, "envParamRequestJson");
    }

    if (!IsSafeEnvId(values_.envId)) {
      SetStatus(LocalizedCopy("请输入有效的 envId，长度不超过 128。",
                              "請輸入有效的 envId，長度不超過 128。",
                              "Enter a valid envId within 128 characters."));
      return false;
    }
    if (!IsAllowedValidationUrl(values_.url)) {
      SetStatus(LocalizedCopy("URL 仅允许 http:// 或 https://。",
                              "URL 僅允許 http:// 或 https://。",
                              "URL must start with http:// or https://."));
      return false;
    }
    if (values_.token.size() > kMaxTokenBytes) {
      SetStatus(LocalizedCopy("userSig 过长，请控制在 32KB 内。",
                              "userSig 過長，請控制在 32KB 內。",
                              "userSig must be within 32KB."));
      return false;
    }
    if (values_.updateRequestControls &&
        (values_.updateProxy.size() > kMaxProxyUrlBytes ||
         values_.updateBridgeProxy.size() > kMaxProxyUrlBytes)) {
      SetStatus("proxy / bridgeProxy must be within 2048 bytes.");
      return false;
    }
    if (!values_.requestJson.empty()) {
      std::string errorMessage;
      if (!ValidateJsonPayload(values_.requestJson, &errorMessage)) {
        SetStatus(errorMessage);
        return false;
      }
      values_.requestJson = PrettyJsonOrRaw(values_.requestJson);
    }
    return true;
  }

  void BindUpdateFieldChanges() {
    if (!values_.updateRequestControls || !mgr_) {
      return;
    }
    auto bind = [this](const std::string &name) {
      if (auto *control = mgr_->FindControl(name)) {
        control->Bind("valuechanged", [this](const wxui::NotifyEvent &) {
          RefreshUpdateRequestJson();
        });
      }
    };
    bind("envParamName");
    bind("envParamSerial");
    bind("envParamRemark");
    bind("envParamCustomerId");
    bind("envParamProxy");
    bind("envParamBridgeProxy");
  }

  void SetText(const std::string &name, const std::string &text) {
    if (!mgr_)
      return;
    if (auto *control = mgr_->FindControl(name)) {
      control->SetText(text);
    }
  }

  void SetReadOnly(const std::string &name) {
    if (!mgr_)
      return;
    if (auto *edit = dynamic_cast<wxui::Edit *>(mgr_->FindControl(name))) {
      edit->SetReadOnly(true);
      return;
    }
    if (auto *edit = dynamic_cast<wxui::RichEdit *>(mgr_->FindControl(name))) {
      edit->SetReadOnly(true);
    }
  }

  void SetVisible(const std::string &name, bool visible) {
    if (!mgr_)
      return;
    if (auto *control = mgr_->FindControl(name)) {
      control->SetVisible(visible);
    }
  }

  void SetStatus(const std::string &text) {
    SetText("envParamStatusText", text);
  }

  template <class Fn> void BindButton(const std::string &name, Fn fn) {
    if (!mgr_)
      return;
    if (auto *button = mgr_->FindControl(name)) {
      button->Bind("click",
                   [fn = std::move(fn)](const wxui::NotifyEvent &) { fn(); });
    }
  }

  EnvironmentParameterValues values_;
  std::string updateRequestBaseJson_;
  wxui::UIManager *mgr_ = nullptr;
};

wxui::DialogSpec MakeSdkInitEchoDialogSpec() {
  wxui::DialogSpec spec;
  spec.name = "sdkInitEcho";
  spec.title =
      LocalizedCopy("SDK 初始化回显", "SDK 初始化回顯", "SDK Init Echo");
  spec.xml = "sdk_init_echo.xml";
  spec.size = wxSize(880, 560);
  spec.center = false;
  return spec;
}

class SdkInitEchoDialog final : public wxui::Dialog {
public:
  SdkInitEchoDialog(wxWindow *parent, std::string summary, std::string json)
      : wxui::Dialog(parent, MakeSdkInitEchoDialogSpec(), wxID_ANY,
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
        summary_(std::move(summary)), json_(std::move(json)) {
    ResourceBundle::ApplyAppIcon(this);
    FontManager::ApplyToWindow(this);
    BuildLayout();
    CentreOnParent();
  }

private:
  void BuildLayout() {
    mgr_ = EnsureUiManager();

    std::string contentError;
    if (!wxui::LoadUiContent(mgr_, ResourceBundle::ResourceRoot(),
                             ResourceBundle::LoadBinary, "sdk_init_echo.xml",
                             &contentError)) {
      wxLogError("SdkInitEchoDialog: %s", contentError.c_str());
    }
    FontManager::ApplyToWindow(mgr_);

    const std::string title =
        LocalizedCopy("SDK 初始化回显", "SDK 初始化回顯", "SDK Init Echo");
    SetTitle(wxui::Utf8ToWxString(title));
    SetText("sdkInitEchoTitle", title);
    SetText("sdkInitEchoSummary", summary_);
    SetText("sdkInitEchoStatusText",
            LocalizedCopy("敏感字段已脱敏显示。", "敏感欄位已脫敏顯示。",
                          "Sensitive fields are redacted."));
    SetText("btnSdkInitEchoClose",
            LocalizedCopy("关闭", "關閉", "Close"));
    SetRichEditValueUtf8(mgr_, "sdkInitEchoJson", json_);
    SetReadOnly("sdkInitEchoJson");

    BindButton("btnSdkInitEchoClose", [this] { EndModal(wxID_OK); });

    SetClientSize(mgr_->GetPreferredSize(wxSize(880, 560)));
    SetMinSize(wxSize(680, 420));
    Layout();
    mgr_->SetSize(GetClientSize());
    mgr_->SendSizeEvent();
  }

  void SetText(const std::string &name, const std::string &text) {
    if (!mgr_)
      return;
    if (auto *control = mgr_->FindControl(name)) {
      control->SetText(text);
    }
  }

  void SetReadOnly(const std::string &name) {
    if (!mgr_)
      return;
    if (auto *edit = dynamic_cast<wxui::RichEdit *>(mgr_->FindControl(name))) {
      edit->SetReadOnly(true);
    }
  }

  template <class Fn> void BindButton(const std::string &name, Fn fn) {
    if (!mgr_)
      return;
    if (auto *button = mgr_->FindControl(name)) {
      button->Bind("click",
                   [fn = std::move(fn)](const wxui::NotifyEvent &) { fn(); });
    }
  }

  std::string summary_;
  std::string json_;
  wxui::UIManager *mgr_ = nullptr;
};

wxui::DialogSpec MakeUserSigRefreshDialogSpec() {
  wxui::DialogSpec spec;
  spec.name = "userSigRefresh";
  spec.title = LocalizedCopy("刷新 userSig", "刷新 userSig",
                             "Refresh userSig");
  spec.xml = "usersig_refresh.xml";
  spec.size = wxSize(840, 520);
  spec.center = false;
  return spec;
}

class UserSigRefreshDialog final : public wxui::Dialog {
public:
  UserSigRefreshDialog(wxWindow *parent, std::string userSig)
      : wxui::Dialog(parent, MakeUserSigRefreshDialogSpec(), wxID_ANY,
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
        userSig_(std::move(userSig)) {
    ResourceBundle::ApplyAppIcon(this);
    FontManager::ApplyToWindow(this);
    BuildLayout();
    CentreOnParent();
  }

  [[nodiscard]] const std::string &requestJson() const {
    return requestJson_;
  }

private:
  void BuildLayout() {
    mgr_ = EnsureUiManager();

    std::string contentError;
    if (!wxui::LoadUiContent(mgr_, ResourceBundle::ResourceRoot(),
                             ResourceBundle::LoadBinary,
                             "usersig_refresh.xml", &contentError)) {
      wxLogError("UserSigRefreshDialog: %s", contentError.c_str());
    }
    FontManager::ApplyToWindow(mgr_);

    const std::string title =
        LocalizedCopy("刷新 userSig", "刷新 userSig", "Refresh userSig");
    SetTitle(wxui::Utf8ToWxString(title));
    SetText("userSigRefreshTitle", title);
    SetText("userSigRefreshHint",
            LocalizedCopy("确认后调用 sdk_token_update 刷新 SDK 鉴权信息。",
                          "確認後呼叫 sdk_token_update 刷新 SDK 鑑權資訊。",
                          "Calls sdk_token_update to refresh SDK auth."));
    SetText("userSigRefreshStatusText",
            LocalizedCopy("userSig 非空，长度控制在 32KB 内。",
                          "userSig 非空，長度控制在 32KB 內。",
                          "userSig must be non-empty and within 32KB."));
    SetText("btnUserSigRefreshCancel",
            LocalizedCopy("取消", "取消", "Cancel"));
    SetText("btnUserSigRefreshApply",
            LocalizedCopy("刷新 userSig", "刷新 userSig",
                          "Refresh userSig"));

    SetRichEditValueUtf8(mgr_, "userSigRefreshToken", userSig_);
    SetReadOnly("userSigRefreshRequestJson");
    RefreshRequestJson();

    if (auto *token = mgr_->FindControl("userSigRefreshToken")) {
      token->Bind("valuechanged", [this](const wxui::NotifyEvent &) {
        userSig_ = GetRichEditValueUtf8(mgr_, "userSigRefreshToken");
        RefreshRequestJson();
      });
    }
    BindButton("btnUserSigRefreshCancel", [this] { EndModal(wxID_CANCEL); });
    BindButton("btnUserSigRefreshApply", [this] {
      if (!CollectValues()) {
        return;
      }
      EndModal(wxID_OK);
    });

    SetClientSize(mgr_->GetPreferredSize(wxSize(840, 520)));
    SetMinSize(wxSize(680, 420));
    Layout();
    mgr_->SetSize(GetClientSize());
    mgr_->SendSizeEvent();
  }

  void RefreshRequestJson() {
    requestJson_ = PrettyJsonOrRaw(BuildTokenUpdateRequestJson(userSig_));
    SetRichEditValueUtf8(mgr_, "userSigRefreshRequestJson", requestJson_);
    SetReadOnly("userSigRefreshRequestJson");
  }

  bool CollectValues() {
    userSig_ = GetRichEditValueUtf8(mgr_, "userSigRefreshToken");
    if (userSig_.empty()) {
      SetText("userSigRefreshStatusText",
              LocalizedCopy("请输入新的 userSig。", "請輸入新的 userSig。",
                            "Enter a new userSig."));
      return false;
    }
    if (userSig_.size() > kMaxTokenBytes) {
      SetText("userSigRefreshStatusText",
              LocalizedCopy("userSig 过长，请控制在 32KB 内。",
                            "userSig 過長，請控制在 32KB 內。",
                            "userSig must be within 32KB."));
      return false;
    }
    RefreshRequestJson();
    return true;
  }

  void SetText(const std::string &name, const std::string &text) {
    if (!mgr_)
      return;
    if (auto *control = mgr_->FindControl(name)) {
      control->SetText(text);
    }
  }

  void SetReadOnly(const std::string &name) {
    if (!mgr_)
      return;
    if (auto *edit = dynamic_cast<wxui::RichEdit *>(mgr_->FindControl(name))) {
      edit->SetReadOnly(true);
    }
  }

  template <class Fn> void BindButton(const std::string &name, Fn fn) {
    if (!mgr_)
      return;
    if (auto *button = mgr_->FindControl(name)) {
      button->Bind("click",
                   [fn = std::move(fn)](const wxui::NotifyEvent &) { fn(); });
    }
  }

  std::string userSig_;
  std::string requestJson_;
  wxui::UIManager *mgr_ = nullptr;
};

wxui::DialogSpec MakeSdkInfoEchoDialogSpec() {
  wxui::DialogSpec spec;
  spec.name = "sdkInfoEcho";
  spec.title =
      LocalizedCopy("SDK 运行时回显", "SDK 執行態回顯", "SDK Runtime Echo");
  spec.xml = "sdk_info_echo.xml";
  spec.size = wxSize(880, 560);
  spec.center = false;
  return spec;
}

wxui::DialogSpec MakeSdkBrowserInfoEchoDialogSpec() {
  wxui::DialogSpec spec;
  spec.name = "sdkBrowserInfoEcho";
  spec.title = LocalizedCopy("浏览器信息回显", "瀏覽器資訊回顯",
                             "Browser Info Echo");
  spec.xml = "sdk_browser_info_echo.xml";
  spec.size = wxSize(880, 560);
  spec.center = false;
  return spec;
}

struct SyncEchoSnapshot {
  std::string summary;
  std::string json;
  std::string status;
};

SyncEchoSnapshot BuildSyncEchoSnapshot(
    const char *summaryPrefix, const char *successStatus,
    const char *failureStatus,
    const std::function<bool(BroSDK::Result *)> &call,
    std::initializer_list<const char *> summaryKeys) {
  BroSDK::Result result;
  const bool called = call ? call(&result) : false;
  SyncEchoSnapshot snapshot;

  const std::string response = TrimUtf8(result.response.Utf8());
  if (result.ok && !response.empty()) {
    snapshot.json = PrettyJsonOrRaw(response);
  } else {
    rapidjson::Document doc(rapidjson::kObjectType);
    auto &allocator = doc.GetAllocator();
    doc.AddMember("called", called, allocator);
    doc.AddMember("ok", result.ok, allocator);
    doc.AddMember("code", result.code, allocator);
    AddStringMember(doc, "message", result.message.Utf8(), allocator);
    if (!response.empty()) {
      AddStringMember(doc, "response", response, allocator);
    }
    snapshot.json = JsonToString(doc, true);
  }

  std::vector<std::string> parts;
  parts.push_back(result.ok ? "ok=true" : "ok=false");
  parts.push_back("code=" + std::to_string(result.code));
  if (!result.message.empty()) {
    std::string message = TrimUtf8(result.message.Utf8());
    constexpr std::size_t kMaxMessageChars = 80;
    if (message.size() > kMaxMessageChars) {
      message = message.substr(0, kMaxMessageChars) + "...";
    }
    if (!message.empty()) {
      parts.push_back("msg=" + message);
    }
  }

  rapidjson::Document responseDoc;
  if (!response.empty() && ParseJsonDocument(response, responseDoc) &&
      responseDoc.IsObject()) {
    for (const char *key : summaryKeys) {
      const std::string value = FindTopLevelDisplayField(responseDoc, {key});
      if (!value.empty()) {
        parts.push_back(std::string(key) + "=" + value);
      }
    }
  }

  std::ostringstream summary;
  summary << summaryPrefix;
  for (std::size_t index = 0; index < parts.size(); ++index) {
    if (index > 0) {
      summary << " · ";
    }
    summary << parts[index];
  }
  snapshot.summary = summary.str();
  snapshot.status = result.ok ? successStatus : failureStatus;
  return snapshot;
}

SyncEchoSnapshot BuildSdkInfoEchoSnapshot() {
  return BuildSyncEchoSnapshot(
      "SDK 运行时返回：", "来自 sdk_info 的运行时 JSON 回显。",
      "sdk_info 调用失败，已回显错误信息。",
      [](BroSDK::Result *result) { return BroSDK::Get().Info(result); },
      {"version", "sdkVersion", "build", "buildNumber", "workDir", "port"});
}

SyncEchoSnapshot BuildSdkBrowserInfoEchoSnapshot() {
  return BuildSyncEchoSnapshot(
      "sdk_browser_info 返回：",
      "来自 sdk_browser_info 的浏览器信息 JSON 回显。",
      "sdk_browser_info 调用失败，已回显错误信息。",
      [](BroSDK::Result *result) { return BroSDK::Get().BrowserInfo(result); },
      {"loaded", "count", "browserCount", "coreCount", "kernel", "version",
       "platform", "arch"});
}

class SdkInfoEchoDialog final : public wxui::Dialog {
public:
  explicit SdkInfoEchoDialog(wxWindow *parent)
      : wxui::Dialog(parent, MakeSdkInfoEchoDialogSpec(), wxID_ANY,
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER) {
    ResourceBundle::ApplyAppIcon(this);
    FontManager::ApplyToWindow(this);
    BuildLayout();
    RefreshSdkInfo();
    CentreOnParent();
  }

private:
  void BuildLayout() {
    mgr_ = EnsureUiManager();

    std::string contentError;
    if (!wxui::LoadUiContent(mgr_, ResourceBundle::ResourceRoot(),
                             ResourceBundle::LoadBinary, "sdk_info_echo.xml",
                             &contentError)) {
      wxLogError("SdkInfoEchoDialog: %s", contentError.c_str());
    }
    FontManager::ApplyToWindow(mgr_);

    const std::string title =
        LocalizedCopy("SDK 运行时回显", "SDK 執行態回顯", "SDK Runtime Echo");
    SetTitle(wxui::Utf8ToWxString(title));
    SetText("sdkInfoEchoTitle", title);
    SetText("sdkInfoEchoSummary",
            LocalizedCopy("SDK 运行时返回：等待回显",
                          "SDK 執行態回傳：等待回顯",
                          "SDK runtime result: waiting"));
    SetText("sdkInfoEchoStatusText",
            LocalizedCopy("来自 sdk_info 的运行时 JSON 回显。",
                          "來自 sdk_info 的執行態 JSON 回顯。",
                          "Runtime JSON echo from sdk_info."));
    SetText("btnSdkInfoEchoRefresh",
            LocalizedCopy("刷新", "重新整理", "Refresh"));
    SetText("btnSdkInfoEchoClose",
            LocalizedCopy("关闭", "關閉", "Close"));
    SetReadOnly("sdkInfoEchoJson");

    BindButton("btnSdkInfoEchoRefresh", [this] { RefreshSdkInfo(); });
    BindButton("btnSdkInfoEchoClose", [this] { EndModal(wxID_OK); });

    SetClientSize(mgr_->GetPreferredSize(wxSize(880, 560)));
    SetMinSize(wxSize(680, 420));
    Layout();
    mgr_->SetSize(GetClientSize());
    mgr_->SendSizeEvent();
  }

  void RefreshSdkInfo() {
    const SyncEchoSnapshot snapshot = BuildSdkInfoEchoSnapshot();
    SetText("sdkInfoEchoSummary", snapshot.summary);
    SetText("sdkInfoEchoStatusText", snapshot.status);
    SetRichEditValueUtf8(mgr_, "sdkInfoEchoJson", snapshot.json);
    SetReadOnly("sdkInfoEchoJson");
  }

  void SetText(const std::string &name, const std::string &text) {
    if (!mgr_)
      return;
    if (auto *control = mgr_->FindControl(name)) {
      control->SetText(text);
    }
  }

  void SetReadOnly(const std::string &name) {
    if (!mgr_)
      return;
    if (auto *edit = dynamic_cast<wxui::RichEdit *>(mgr_->FindControl(name))) {
      edit->SetReadOnly(true);
    }
  }

  template <class Fn> void BindButton(const std::string &name, Fn fn) {
    if (!mgr_)
      return;
    if (auto *button = mgr_->FindControl(name)) {
      button->Bind("click",
                   [fn = std::move(fn)](const wxui::NotifyEvent &) { fn(); });
    }
  }

  wxui::UIManager *mgr_ = nullptr;
};

class SdkBrowserInfoEchoDialog final : public wxui::Dialog {
public:
  explicit SdkBrowserInfoEchoDialog(wxWindow *parent)
      : wxui::Dialog(parent, MakeSdkBrowserInfoEchoDialogSpec(), wxID_ANY,
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER) {
    ResourceBundle::ApplyAppIcon(this);
    FontManager::ApplyToWindow(this);
    BuildLayout();
    RefreshBrowserInfo();
    CentreOnParent();
  }

private:
  void BuildLayout() {
    mgr_ = EnsureUiManager();

    std::string contentError;
    if (!wxui::LoadUiContent(mgr_, ResourceBundle::ResourceRoot(),
                             ResourceBundle::LoadBinary,
                             "sdk_browser_info_echo.xml", &contentError)) {
      wxLogError("SdkBrowserInfoEchoDialog: %s", contentError.c_str());
    }
    FontManager::ApplyToWindow(mgr_);

    const std::string title = LocalizedCopy(
        "浏览器信息回显", "瀏覽器資訊回顯", "Browser Info Echo");
    SetTitle(wxui::Utf8ToWxString(title));
    SetText("sdkBrowserInfoEchoTitle", title);
    SetText("sdkBrowserInfoEchoSummary",
            LocalizedCopy("sdk_browser_info 返回：等待回显",
                          "sdk_browser_info 回傳：等待回顯",
                          "sdk_browser_info result: waiting"));
    SetText("sdkBrowserInfoEchoStatusText",
            LocalizedCopy("来自 sdk_browser_info 的浏览器信息 JSON 回显。",
                          "來自 sdk_browser_info 的瀏覽器資訊 JSON 回顯。",
                          "Browser info JSON echo from sdk_browser_info."));
    SetText("btnSdkBrowserInfoEchoRefresh",
            LocalizedCopy("刷新", "重新整理", "Refresh"));
    SetText("btnSdkBrowserInfoEchoClose",
            LocalizedCopy("关闭", "關閉", "Close"));
    SetReadOnly("sdkBrowserInfoEchoJson");

    BindButton("btnSdkBrowserInfoEchoRefresh",
               [this] { RefreshBrowserInfo(); });
    BindButton("btnSdkBrowserInfoEchoClose", [this] { EndModal(wxID_OK); });

    SetClientSize(mgr_->GetPreferredSize(wxSize(880, 560)));
    SetMinSize(wxSize(680, 420));
    Layout();
    mgr_->SetSize(GetClientSize());
    mgr_->SendSizeEvent();
  }

  void RefreshBrowserInfo() {
    const SyncEchoSnapshot snapshot = BuildSdkBrowserInfoEchoSnapshot();
    SetText("sdkBrowserInfoEchoSummary", snapshot.summary);
    SetText("sdkBrowserInfoEchoStatusText", snapshot.status);
    SetRichEditValueUtf8(mgr_, "sdkBrowserInfoEchoJson", snapshot.json);
    SetReadOnly("sdkBrowserInfoEchoJson");
  }

  void SetText(const std::string &name, const std::string &text) {
    if (!mgr_)
      return;
    if (auto *control = mgr_->FindControl(name)) {
      control->SetText(text);
    }
  }

  void SetReadOnly(const std::string &name) {
    if (!mgr_)
      return;
    if (auto *edit = dynamic_cast<wxui::RichEdit *>(mgr_->FindControl(name))) {
      edit->SetReadOnly(true);
    }
  }

  template <class Fn> void BindButton(const std::string &name, Fn fn) {
    if (!mgr_)
      return;
    if (auto *button = mgr_->FindControl(name)) {
      button->Bind("click",
                   [fn = std::move(fn)](const wxui::NotifyEvent &) { fn(); });
    }
  }

  wxui::UIManager *mgr_ = nullptr;
};

wxui::DialogSpec MakeBrowserInstallDialogSpec() {
  wxui::DialogSpec spec;
  spec.name = "browserInstall";
  spec.title =
      LocalizedCopy("安装浏览器", "安裝瀏覽器", "Install Browser");
  spec.xml = "browser_install.xml";
  spec.size = wxSize(780, 460);
  spec.center = false;
  return spec;
}

class BrowserInstallDialog final : public wxui::Dialog {
public:
  explicit BrowserInstallDialog(MainFrame *parent)
      : wxui::Dialog(parent, MakeBrowserInstallDialogSpec(), wxID_ANY,
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
        parentFrame_(parent) {
    ResourceBundle::ApplyAppIcon(this);
    FontManager::ApplyToWindow(this);
    BuildLayout();
    CentreOnParent();
  }

  ~BrowserInstallDialog() override {
    if (parentFrame_) {
      parentFrame_->AttachBrowserInstallUi(nullptr);
    }
  }

private:
  void BuildLayout() {
    mgr_ = EnsureUiManager();

    std::string contentError;
    if (!wxui::LoadUiContent(mgr_, ResourceBundle::ResourceRoot(),
                             ResourceBundle::LoadBinary,
                             "browser_install.xml", &contentError)) {
      wxLogError("BrowserInstallDialog: %s", contentError.c_str());
    }
    FontManager::ApplyToWindow(mgr_);

    const std::string title =
        LocalizedCopy("安装浏览器", "安裝瀏覽器", "Install Browser");
    SetTitle(wxui::Utf8ToWxString(title));
    SetText("browserInstallTitle", title);
    SetText("browserInstallHint",
            LocalizedCopy(
                "选择 SDK 初始化返回的可安装内核；已安装且 md5 一致的版本会标记并禁用。",
                "選擇 SDK 初始化回傳的可安裝核心；已安裝且 md5 一致的版本會標記並停用。",
                "Choose installable browser cores from SDK init; installed "
                "cores with matching md5 are marked and disabled."));
    SetText("browserInstallStatusText",
            LocalizedCopy("安装进度会同步写入运行日志。",
                          "安裝進度會同步寫入執行日誌。",
                          "Install progress is also written to the runtime "
                          "log."));
    SetText("btnBrowserInstallClose",
            LocalizedCopy("关闭", "關閉", "Close"));
    SetText("btnDiagBrowserInstallRefresh",
            LocalizedCopy("刷新", "重新整理", "Refresh"));
    SetText("btnDiagBrowserInstall",
            LocalizedCopy("安装", "安裝", "Install"));

    if (parentFrame_) {
      parentFrame_->AttachBrowserInstallUi(mgr_);
      parentFrame_->PopulateDiagnosticBrowserInstallControls();
      parentFrame_->BindDiagnosticBrowserInstallControls();
    }

    BindButton("btnBrowserInstallClose", [this] { EndModal(wxID_OK); });

    SetClientSize(mgr_->GetPreferredSize(wxSize(780, 460)));
    SetMinSize(wxSize(640, 340));
    Layout();
    mgr_->SetSize(GetClientSize());
    mgr_->SendSizeEvent();
  }

  void SetText(const std::string &name, const std::string &text) {
    if (!mgr_)
      return;
    if (auto *control = mgr_->FindControl(name)) {
      control->SetText(text);
    }
  }

  template <class Fn> void BindButton(const std::string &name, Fn fn) {
    if (!mgr_)
      return;
    if (auto *button = mgr_->FindControl(name)) {
      button->Bind("click",
                   [fn = std::move(fn)](const wxui::NotifyEvent &) { fn(); });
    }
  }

  MainFrame *parentFrame_ = nullptr;
  wxui::UIManager *mgr_ = nullptr;
};

wxui::DialogSpec MakeBrowserInstallCacheCleanupDialogSpec() {
  wxui::DialogSpec spec;
  spec.name = "browserInstallCacheCleanup";
  spec.title = LocalizedCopy("清理安装缓存", "清理安裝快取",
                             "Cleanup Install Cache");
  spec.xml = "browser_cache_cleanup.xml";
  spec.size = wxSize(760, 430);
  spec.center = false;
  return spec;
}

class BrowserInstallCacheCleanupDialog final : public wxui::Dialog {
public:
  explicit BrowserInstallCacheCleanupDialog(MainFrame *parent)
      : wxui::Dialog(parent, MakeBrowserInstallCacheCleanupDialogSpec(),
                     wxID_ANY, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
        parentFrame_(parent) {
    ResourceBundle::ApplyAppIcon(this);
    FontManager::ApplyToWindow(this);
    BuildLayout();
    CentreOnParent();
  }

  ~BrowserInstallCacheCleanupDialog() override {
    if (parentFrame_) {
      parentFrame_->AttachBrowserInstallCacheCleanupUi(nullptr);
    }
  }

private:
  void BuildLayout() {
    mgr_ = EnsureUiManager();

    std::string contentError;
    if (!wxui::LoadUiContent(mgr_, ResourceBundle::ResourceRoot(),
                             ResourceBundle::LoadBinary,
                             "browser_cache_cleanup.xml", &contentError)) {
      wxLogError("BrowserInstallCacheCleanupDialog: %s",
                 contentError.c_str());
    }
    FontManager::ApplyToWindow(mgr_);

    const std::string title = LocalizedCopy("清理安装缓存", "清理安裝快取",
                                            "Cleanup Install Cache");
    SetTitle(wxui::Utf8ToWxString(title));
    SetText("browserCacheCleanupTitle", title);
    SetText("browserCacheCleanupHint",
            LocalizedCopy(
                "清理 SDK 下载浏览器内核时留下的 .cache 安装缓存；不会删除已安装的浏览器内核。",
                "清理 SDK 下載瀏覽器核心時留下的 .cache 安裝快取；不會刪除已安裝的瀏覽器核心。",
                "Remove .cache files left by browser-core downloads; installed "
                "browser cores are kept."));
    SetText("browserCacheCleanupAll",
            LocalizedCopy("全部安装缓存", "全部安裝快取",
                          "All Install Cache"));
    SetText("browserCacheCleanupSelected",
            LocalizedCopy("指定已安装版本", "指定已安裝版本",
                          "Selected Installed Versions"));
    SetText("browserCacheCleanupStatusText",
            LocalizedCopy("默认清理 .cache 下所有安装缓存。",
                          "預設清理 .cache 下所有安裝快取。",
                          "By default, all .cache install files are removed."));
    SetText("btnBrowserCacheCleanupRefresh",
            LocalizedCopy("刷新", "重新整理", "Refresh"));
    SetText("btnBrowserCacheCleanupClose",
            LocalizedCopy("关闭", "關閉", "Close"));
    SetText("btnBrowserCacheCleanupRun",
            LocalizedCopy("清理", "清理", "Cleanup"));

    if (parentFrame_) {
      parentFrame_->AttachBrowserInstallCacheCleanupUi(mgr_);
      parentFrame_->PopulateBrowserInstallCacheCleanupControls();
      parentFrame_->BindBrowserInstallCacheCleanupControls();
    }

    BindButton("btnBrowserCacheCleanupClose", [this] { EndModal(wxID_OK); });

    SetClientSize(mgr_->GetPreferredSize(wxSize(760, 430)));
    SetMinSize(wxSize(620, 340));
    Layout();
    mgr_->SetSize(GetClientSize());
    mgr_->SendSizeEvent();
  }

  void SetText(const std::string &name, const std::string &text) {
    if (!mgr_)
      return;
    if (auto *control = mgr_->FindControl(name)) {
      control->SetText(text);
    }
  }

  template <class Fn> void BindButton(const std::string &name, Fn fn) {
    if (!mgr_)
      return;
    if (auto *button = mgr_->FindControl(name)) {
      button->Bind("click",
                   [fn = std::move(fn)](const wxui::NotifyEvent &) { fn(); });
    }
  }

  MainFrame *parentFrame_ = nullptr;
  wxui::UIManager *mgr_ = nullptr;
};

wxui::DialogSpec MakeEnvironmentCreateDialogSpec() {
  wxui::DialogSpec spec;
  spec.name = "environmentCreate";
  spec.title = LocalizedCopy("创建环境", "建立環境", "Create Environment");
  spec.xml = "environment_create.xml";
  spec.size = wxSize(960, 660);
  spec.center = false;
  return spec;
}

class EnvironmentCreateDialog final : public wxui::Dialog {
public:
  EnvironmentCreateDialog(wxWindow *parent, std::string initialRequestJson)
      : wxui::Dialog(parent, MakeEnvironmentCreateDialogSpec(), wxID_ANY,
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
        initialRequestJson_(std::move(initialRequestJson)) {
    ResourceBundle::ApplyAppIcon(this);
    FontManager::ApplyToWindow(this);
    BuildLayout();
    CentreOnParent();
  }

  [[nodiscard]] const std::string &requestJson() const {
    return requestJson_;
  }

private:
  void BuildLayout() {
    mgr_ = EnsureUiManager();

    std::string contentError;
    if (!wxui::LoadUiContent(mgr_, ResourceBundle::ResourceRoot(),
                             ResourceBundle::LoadBinary,
                             "environment_create.xml", &contentError)) {
      wxLogError("EnvironmentCreateDialog: %s", contentError.c_str());
    }
    FontManager::ApplyToWindow(mgr_);

    const std::string title =
        LocalizedCopy("创建环境", "建立環境", "Create Environment");
    SetTitle(wxui::Utf8ToWxString(title));
    SetText("envCreateTitle", title);
    SetText("envCreateHint",
            LocalizedCopy("填写后端环境创建参数，确认后将调用 EnvCreate。",
                          "填寫後端環境建立參數，確認後將呼叫 EnvCreate。",
                          "Enter backend create parameters; confirmation "
                          "calls EnvCreate."));
    SetText("btnEnvCreateRefreshJson",
            LocalizedCopy("刷新 JSON", "重新整理 JSON", "Refresh JSON"));
    SetText("btnEnvCreateCancel", LocalizedCopy("取消", "取消", "Cancel"));
    SetText("btnEnvCreateApply", LocalizedCopy("创建", "建立", "Create"));
    SetStatus(LocalizedCopy("确认后将调用 EnvCreate，并刷新环境列表。",
                            "確認後將呼叫 EnvCreate，並重新整理環境清單。",
                            "Confirm to call EnvCreate and refresh the "
                            "environment list."));

    if (!TrimUtf8(initialRequestJson_).empty()) {
      ApplyEnvCreateRequestJsonToUi(mgr_, initialRequestJson_);
    }
    ApplyEnvCreateKernelVersionRules(mgr_);
    UpdateRequestJson();
    SetReadOnly("diagEnvCreateJson");

    BindCreateFieldChanges();
    BindButton("btnEnvCreateRefreshJson", [this] { UpdateRequestJson(); });
    BindButton("btnEnvCreateCancel", [this] { EndModal(wxID_CANCEL); });
    BindButton("btnEnvCreateApply", [this] {
      if (CollectRequest()) {
        EndModal(wxID_OK);
      }
    });

    SetClientSize(mgr_->GetPreferredSize(wxSize(960, 660)));
    SetMinSize(wxSize(760, 520));
    Layout();
    mgr_->SetSize(GetClientSize());
    mgr_->SendSizeEvent();
  }

  void BindCreateFieldChanges() {
    if (!mgr_)
      return;
    auto bind = [this](const std::string &name) {
      if (auto *control = mgr_->FindControl(name)) {
        control->Bind("valuechanged",
                      [this](const wxui::NotifyEvent &) { UpdateRequestJson(); });
      }
    };
    for (const char *name :
         {"diagEnvCreateName", "diagEnvCreateRemark", "diagEnvCreateCustomerId",
          "diagEnvCreateProxy", "diagEnvCreateBridgeProxy",
          "diagEnvCreateSystem", "diagEnvCreateKernelVersion",
          "diagEnvCreateUaVersion", "diagEnvCreateZone",
          "diagEnvCreateLanguage"}) {
      bind(name);
    }
    auto bindSelection = [this](const std::string &name) {
      if (auto *control = mgr_->FindControl(name)) {
        control->Bind("selchanged", [this, name](const wxui::NotifyEvent &) {
          if (name == "diagEnvCreateKernel") {
            ApplyEnvCreateKernelVersionRules(mgr_);
          }
          UpdateRequestJson();
        });
      }
    };
    for (const char *name : {"diagEnvCreateTopic", "diagEnvCreateKernel"}) {
      bindSelection(name);
    }
  }

  void UpdateRequestJson() {
    if (!mgr_)
      return;
    requestJson_ = BuildEnvCreateRequestJsonFromUi(mgr_);
    SetRichEditValueUtf8(mgr_, "diagEnvCreateJson", requestJson_);
  }

  bool CollectRequest() {
    UpdateRequestJson();
    std::string errorMessage;
    if (!ValidateJsonPayload(requestJson_, &errorMessage)) {
      SetStatus(errorMessage);
      return false;
    }
    requestJson_ = PrettyJsonOrRaw(requestJson_);
    SetRichEditValueUtf8(mgr_, "diagEnvCreateJson", requestJson_);
    return true;
  }

  void SetText(const std::string &name, const std::string &text) {
    if (!mgr_)
      return;
    if (auto *control = mgr_->FindControl(name)) {
      control->SetText(text);
    }
  }

  void SetReadOnly(const std::string &name) {
    if (!mgr_)
      return;
    if (auto *edit = dynamic_cast<wxui::RichEdit *>(mgr_->FindControl(name))) {
      edit->SetReadOnly(true);
    }
  }

  void SetStatus(const std::string &text) {
    SetText("envCreateStatusText", text);
  }

  template <class Fn> void BindButton(const std::string &name, Fn fn) {
    if (!mgr_)
      return;
    if (auto *button = mgr_->FindControl(name)) {
      button->Bind("click",
                   [fn = std::move(fn)](const wxui::NotifyEvent &) { fn(); });
    }
  }

  std::string initialRequestJson_;
  std::string requestJson_;
  wxui::UIManager *mgr_ = nullptr;
};

struct EnvironmentCookiesValues {
  std::string envId;
  std::string name;
  std::string cookiesJson;
  std::string statusText;
};

wxui::DialogSpec MakeEnvironmentCookiesDialogSpec() {
  wxui::DialogSpec spec;
  spec.name = "environmentCookies";
  spec.title =
      LocalizedCopy("环境 cookies", "環境 cookies", "Environment Cookies");
  spec.xml = "environment_cookies.xml";
  spec.size = wxSize(760, 520);
  spec.center = false;
  return spec;
}

class EnvironmentCookiesDialog final : public wxui::Dialog {
public:
  EnvironmentCookiesDialog(wxWindow *parent, EnvironmentCookiesValues values)
      : wxui::Dialog(parent, MakeEnvironmentCookiesDialogSpec(), wxID_ANY,
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
        values_(std::move(values)) {
    ResourceBundle::ApplyAppIcon(this);
    FontManager::ApplyToWindow(this);
    BuildLayout();
    CentreOnParent();
  }

private:
  void BuildLayout() {
    mgr_ = EnsureUiManager();

    std::string contentError;
    if (!wxui::LoadUiContent(mgr_, ResourceBundle::ResourceRoot(),
                             ResourceBundle::LoadBinary,
                             "environment_cookies.xml", &contentError)) {
      wxLogError("EnvironmentCookiesDialog: %s", contentError.c_str());
    }
    FontManager::ApplyToWindow(mgr_);

    SetTitle(wxui::Utf8ToWxString(
        LocalizedCopy("环境 cookies", "環境 cookies", "Environment Cookies")));
    SetText("envCookiesTitle", LocalizedCopy("环境 cookies", "環境 cookies",
                                             "Environment Cookies"));
    SetText("envCookiesNameLabel", LocalizedCopy("名称", "名稱", "Name"));
    SetText("envCookiesJsonLabel", "cookies:");
    SetText("btnEnvCookiesClose", LocalizedCopy("关闭", "關閉", "Close"));
    SetText("envCookiesStatusText", values_.statusText);

    SetEditValueUtf8(mgr_, "envCookiesEnvId", values_.envId);
    SetEditValueUtf8(mgr_, "envCookiesName", values_.name);
    SetRichEditValueUtf8(mgr_, "envCookiesJson", values_.cookiesJson);
    SetReadOnly("envCookiesEnvId");
    SetReadOnly("envCookiesName");
    SetReadOnly("envCookiesJson");

    BindButton("btnEnvCookiesClose", [this] { EndModal(wxID_OK); });

    SetClientSize(mgr_->GetPreferredSize(wxSize(760, 520)));
    SetMinSize(wxSize(620, 420));
    Layout();
    mgr_->SetSize(GetClientSize());
    mgr_->SendSizeEvent();
  }

  void SetText(const std::string &name, const std::string &text) {
    if (!mgr_)
      return;
    if (auto *control = mgr_->FindControl(name)) {
      control->SetText(text);
    }
  }

  void SetReadOnly(const std::string &name) {
    if (!mgr_)
      return;
    if (auto *edit = dynamic_cast<wxui::Edit *>(mgr_->FindControl(name))) {
      edit->SetReadOnly(true);
      return;
    }
    if (auto *edit = dynamic_cast<wxui::RichEdit *>(mgr_->FindControl(name))) {
      edit->SetReadOnly(true);
    }
  }

  template <class Fn> void BindButton(const std::string &name, Fn fn) {
    if (!mgr_)
      return;
    if (auto *button = mgr_->FindControl(name)) {
      button->Bind("click",
                   [fn = std::move(fn)](const wxui::NotifyEvent &) { fn(); });
    }
  }

  EnvironmentCookiesValues values_;
  wxui::UIManager *mgr_ = nullptr;
};

struct CookieHistoryEntry {
  std::string savedAt;
  std::string historyId;
  std::string size;
  std::string profile;
  std::string md5;
  std::string rawJson;
};

bool ParseCookieHistoryResponse(const std::string &response,
                                std::vector<CookieHistoryEntry> *entries,
                                std::string *errorMessage) {
  if (entries)
    entries->clear();
  if (errorMessage)
    errorMessage->clear();

  rapidjson::Document doc;
  if (!ParseJsonDocument(response, doc) || !doc.IsObject()) {
    if (errorMessage)
      *errorMessage = "Cookie 历史返回不是有效 JSON 对象。";
    return false;
  }

  const auto data = doc.FindMember("data");
  if (data == doc.MemberEnd() || !data->value.IsArray()) {
    if (errorMessage)
      *errorMessage = "Cookie 历史返回缺少 data 数组。";
    return false;
  }

  if (!entries)
    return true;
  entries->reserve(data->value.Size());
  for (const auto &item : data->value.GetArray()) {
    if (!item.IsObject())
      continue;
    CookieHistoryEntry entry;
    entry.savedAt = FindTopLevelDisplayField(item, {"updatedAt", "createdAt"});
    entry.historyId = FindTopLevelDisplayField(item, {"historyId", "id"});
    entry.size = FindTopLevelDisplayField(item, {"size"});
    if (!entry.size.empty())
      entry.size += " B";
    entry.profile = FindTopLevelDisplayField(item, {"profile"});
    entry.md5 = FindTopLevelDisplayField(item, {"md5"});
    entry.rawJson = JsonToString(item, false);
    entries->push_back(std::move(entry));
  }
  return true;
}

std::string BuildCookieEnvRequestJson(const std::string &envId) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  doc.AddMember(
      "envId",
      rapidjson::Value(envId.c_str(),
                       static_cast<rapidjson::SizeType>(envId.size()),
                       allocator),
      allocator);
  return JsonToString(doc, false);
}

bool BuildCookieSetRequestJson(const std::string &envId,
                               const std::string &cookiesJson,
                               std::string *request, std::size_t *cookieCount,
                               std::string *errorMessage) {
  if (request)
    request->clear();
  if (cookieCount)
    *cookieCount = 0;
  rapidjson::Document cookies;
  if (!ParseJsonDocument(cookiesJson, cookies) || !cookies.IsArray()) {
    if (errorMessage)
      *errorMessage = "编辑区必须是有效的 Cookie JSON 数组。";
    return false;
  }

  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  doc.AddMember(
      "envId",
      rapidjson::Value(envId.c_str(),
                       static_cast<rapidjson::SizeType>(envId.size()),
                       allocator),
      allocator);
  rapidjson::Value cookiesValue;
  cookiesValue.CopyFrom(cookies, allocator);
  doc.AddMember("cookies", cookiesValue.Move(), allocator);
  if (request)
    *request = JsonToString(doc, false);
  if (cookieCount)
    *cookieCount = cookies.Size();
  return true;
}

bool BuildCookieHealthRequestJson(const std::string &cookiesJson,
                                  std::string *request,
                                  std::size_t *cookieCount,
                                  std::string *errorMessage) {
  if (request)
    request->clear();
  if (cookieCount)
    *cookieCount = 0;
  if (errorMessage)
    errorMessage->clear();

  rapidjson::Document cookies;
  if (!ParseJsonDocument(cookiesJson, cookies) || !cookies.IsArray()) {
    if (errorMessage)
      *errorMessage = "编辑区必须是有效的 Cookie JSON 数组。";
    return false;
  }

  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  rapidjson::Value cookiesValue;
  cookiesValue.CopyFrom(cookies, allocator);
  doc.AddMember("cookies", cookiesValue.Move(), allocator);
  if (request)
    *request = JsonToString(doc, false);
  if (cookieCount)
    *cookieCount = cookies.Size();
  return true;
}

bool BuildCookieRemoteRequestJson(const CookieHistoryEntry &entry,
                                  const std::string &envId,
                                  std::string *request,
                                  std::string *errorMessage) {
  if (request)
    request->clear();
  rapidjson::Document doc;
  if (!ParseJsonDocument(entry.rawJson, doc) || !doc.IsObject()) {
    if (errorMessage)
      *errorMessage = "选中的 Cookie 历史节点不是有效 JSON。";
    return false;
  }

  const std::string historyEnvId =
      FindTopLevelDisplayField(doc, {"envId"});
  if (!historyEnvId.empty() && historyEnvId != envId) {
    if (errorMessage)
      *errorMessage = "选中的 Cookie 历史节点不属于当前环境。";
    return false;
  }

  auto &allocator = doc.GetAllocator();
  if (historyEnvId.empty()) {
    doc.AddMember(
        "envId",
        rapidjson::Value(envId.c_str(),
                         static_cast<rapidjson::SizeType>(envId.size()),
                         allocator),
        allocator);
  }
  const auto fileUrl = doc.FindMember("fileUrl");
  if (fileUrl == doc.MemberEnd() || !fileUrl->value.IsString() ||
      fileUrl->value.GetStringLength() == 0) {
    if (errorMessage)
      *errorMessage = "选中的 Cookie 历史节点缺少 fileUrl。";
    return false;
  }
  const auto md5 = doc.FindMember("md5");
  if (md5 == doc.MemberEnd() || !md5->value.IsString() ||
      md5->value.GetStringLength() == 0) {
    if (errorMessage)
      *errorMessage = "选中的 Cookie 历史节点缺少 md5。";
    return false;
  }
  if (request)
    *request = JsonToString(doc, false);
  return true;
}

bool NormalizeCookieArrayJson(const std::string &response,
                              std::string *cookiesJson,
                              std::size_t *cookieCount) {
  if (cookiesJson)
    cookiesJson->clear();
  if (cookieCount)
    *cookieCount = 0;
  rapidjson::Document doc;
  if (!ParseJsonDocument(response, doc) || !doc.IsArray())
    return false;
  if (cookiesJson)
    *cookiesJson = JsonToString(doc, true);
  if (cookieCount)
    *cookieCount = doc.Size();
  return true;
}

wxui::DialogSpec MakeCookieHealthResultDialogSpec() {
  wxui::DialogSpec spec;
  spec.name = "cookieHealthResult";
  spec.title = LocalizedCopy("Cookie 健康检查", "Cookie 健康檢查",
                             "Cookie Health Check");
  spec.xml = "cookie_health_result.xml";
  spec.size = wxSize(860, 620);
  spec.center = false;
  return spec;
}

class CookieHealthResultDialog final : public wxui::Dialog {
public:
  CookieHealthResultDialog(wxWindow *parent, std::string resultJson,
                           std::size_t cookieCount)
      : wxui::Dialog(parent, MakeCookieHealthResultDialogSpec(), wxID_ANY,
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
        resultJson_(std::move(resultJson)), cookieCount_(cookieCount) {
    ResourceBundle::ApplyAppIcon(this);
    FontManager::ApplyToWindow(this);
    BuildLayout();
    CentreOnParent();
  }

private:
  void BuildLayout() {
    mgr_ = EnsureUiManager();
    std::string contentError;
    if (!wxui::LoadUiContent(mgr_, ResourceBundle::ResourceRoot(),
                             ResourceBundle::LoadBinary,
                             "cookie_health_result.xml", &contentError)) {
      wxLogError("CookieHealthResultDialog: %s", contentError.c_str());
    }
    FontManager::ApplyToWindow(mgr_);

    const std::string title =
        LocalizedCopy("Cookie 健康检查", "Cookie 健康檢查",
                      "Cookie Health Check");
    const std::string summary =
        std::string(LocalizedCopy("已扫描 ", "已掃描 ", "Checked ")) +
        std::to_string(cookieCount_) +
        LocalizedCopy(" 条 Cookie。", " 筆 Cookie。", " cookies.");
    SetTitle(wxui::Utf8ToWxString(title));
    SetText("cookieHealthTitle", title);
    SetText("cookieHealthSummary", summary);
    SetText("cookieHealthStatus",
            LocalizedCopy("健康检查完成。", "健康檢查完成。",
                          "Health check completed."));
    SetText("btnCookieHealthClose",
            LocalizedCopy("关闭", "關閉", "Close"));
    SetRichEditValueUtf8(mgr_, "cookieHealthJson", resultJson_);
    SetReadOnly("cookieHealthJson");
    BindButton("btnCookieHealthClose", [this] { EndModal(wxID_OK); });

    SetClientSize(mgr_->GetPreferredSize(wxSize(860, 620)));
    SetMinSize(wxSize(640, 440));
    Layout();
    mgr_->SetSize(GetClientSize());
    mgr_->SendSizeEvent();
  }

  void SetText(const std::string &name, const std::string &text) {
    if (!mgr_)
      return;
    if (auto *control = mgr_->FindControl(name))
      control->SetText(text);
  }

  void SetReadOnly(const std::string &name) {
    if (!mgr_)
      return;
    if (auto *edit = dynamic_cast<wxui::RichEdit *>(mgr_->FindControl(name)))
      edit->SetReadOnly(true);
  }

  template <class Fn> void BindButton(const std::string &name, Fn fn) {
    if (!mgr_)
      return;
    if (auto *button = mgr_->FindControl(name)) {
      button->Bind("click",
                   [fn = std::move(fn)](const wxui::NotifyEvent &) { fn(); });
    }
  }

  std::string resultJson_;
  std::size_t cookieCount_ = 0;
  wxui::UIManager *mgr_ = nullptr;
};

wxui::DialogSpec MakeEnvironmentCookieEditorDialogSpec() {
  wxui::DialogSpec spec;
  spec.name = "environmentCookieEditor";
  spec.title = "[cookies-edit]";
  spec.xml = "environment_cookie_editor.xml";
  spec.size = wxSize(980, 700);
  spec.center = false;
  return spec;
}

class EnvironmentCookieEditorDialog final : public wxui::Dialog {
public:
  EnvironmentCookieEditorDialog(wxWindow *parent, std::string envId,
                                std::string name)
      : wxui::Dialog(parent, MakeEnvironmentCookieEditorDialogSpec(), wxID_ANY,
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
        envId_(std::move(envId)), name_(std::move(name)) {
    ResourceBundle::ApplyAppIcon(this);
    FontManager::ApplyToWindow(this);
    BuildLayout();
    CentreOnParent();
  }

  ~EnvironmentCookieEditorDialog() override {
    if (alive_)
      alive_->store(false);
  }

  void StartHistoryLoad() {
    if (historyLoadStarted_ || busy_)
      return;
    historyLoadStarted_ = true;
    SetBusy(true, LocalizedCopy("正在读取 Cookie 历史...",
                                "正在讀取 Cookie 歷史...",
                                "Loading Cookie history..."));
    const std::string request = BuildCookieEnvRequestJson(envId_);
    auto alive = alive_;
    std::thread([this, alive, request] {
      BroSDK::Result result;
      const bool called = BroSDK::Get().GetCookieHistory(request, &result);
      if (!called && result.message.empty()) {
        result.ok = false;
        result.message = "BroSDK GetCookieHistory 调用失败。";
      }
      wxTheApp->CallAfter([this, alive, result = std::move(result)]() mutable {
        if (!alive || !alive->load())
          return;
        OnHistoryLoaded(std::move(result));
      });
    }).detach();
  }

private:
  enum class Action { GetLocal, SetLocal, GetRemote, SetRemote, HealthCheck };

  static const char *ActionName(Action action) {
    switch (action) {
    case Action::GetLocal:
      return "Get Local";
    case Action::SetLocal:
      return "Set Local";
    case Action::GetRemote:
      return "Get Remote";
    case Action::SetRemote:
      return "Set Remote";
    case Action::HealthCheck:
      return "Check Cookies";
    }
    return "Cookie";
  }

  void BuildLayout() {
    mgr_ = EnsureUiManager();
    std::string contentError;
    if (!wxui::LoadUiContent(mgr_, ResourceBundle::ResourceRoot(),
                             ResourceBundle::LoadBinary,
                             "environment_cookie_editor.xml",
                             &contentError)) {
      wxLogError("EnvironmentCookieEditorDialog: %s", contentError.c_str());
    }
    FontManager::ApplyToWindow(mgr_);

    SetTitle(wxui::Utf8ToWxString("[cookies-edit]"));
    SetText("cookieEditorTitle", "[cookies-edit]");
    SetText("cookieEditorNameLabel", LocalizedCopy("名称", "名稱", "Name"));
    SetText("cookieEditorHistoryLabel",
            LocalizedCopy("Cookie 历史", "Cookie 歷史", "Cookie History"));
    SetText("cookieEditorJsonLabel",
            LocalizedCopy("cookies JSON 数组", "cookies JSON 陣列",
                          "Cookies JSON Array"));
    SetText("btnCookieEditorClose", LocalizedCopy("关闭", "關閉", "Close"));
    SetText("btnCookieHealthCheck",
            LocalizedCopy("校验 Cookies", "檢查 Cookies", "Check Cookies"));
    SetEditValueUtf8(mgr_, "cookieEditorEnvId", envId_);
    SetEditValueUtf8(mgr_, "cookieEditorName", name_);
    SetRichEditValueUtf8(mgr_, "cookieEditorJson", "[]");
    SetReadOnly("cookieEditorEnvId");
    SetReadOnly("cookieEditorName");

    historyList_ = dynamic_cast<wxui::List *>(
        mgr_->FindControl("cookieEditorHistoryList"));
    if (historyList_) {
      if (auto *header = historyList_->GetHeader()) {
        const std::array<const char *, 5> titles = {
            LocalizedCopy("保存时间", "儲存時間", "Saved At"),
            LocalizedCopy("历史 ID", "歷史 ID", "History ID"),
            LocalizedCopy("大小", "大小", "Size"), "Profile", "MD5"};
        for (std::size_t i = 0; i < titles.size(); ++i) {
          if (auto *child = header->GetChild(i))
            child->SetText(titles[i]);
        }
      }
      historyList_->Bind("itemselect", [this](const wxui::NotifyEvent &event) {
        OnHistorySelected(event.param1);
      });
    }

    BindActionButton("btnCookieGetLocal", Action::GetLocal, 0);
    BindActionButton("btnCookieSetLocal", Action::SetLocal, 1);
    BindActionButton("btnCookieGetRemote", Action::GetRemote, 2);
    BindActionButton("btnCookieSetRemote", Action::SetRemote, 3);
    BindActionButton("btnCookieHealthCheck", Action::HealthCheck, 4);
    BindButton("btnCookieEditorClose", [this] { EndModal(wxID_OK); });

    SetStatus(LocalizedCopy("等待读取 Cookie 历史。",
                            "等待讀取 Cookie 歷史。",
                            "Waiting to load Cookie history."));
    UpdateEnabledState();
    SetClientSize(mgr_->GetPreferredSize(wxSize(980, 700)));
    SetMinSize(wxSize(760, 560));
    Layout();
    mgr_->SetSize(GetClientSize());
    mgr_->SendSizeEvent();
  }

  void SetText(const std::string &name, const std::string &text) {
    if (!mgr_)
      return;
    if (auto *control = mgr_->FindControl(name))
      control->SetText(text);
  }

  void SetReadOnly(const std::string &name) {
    if (!mgr_)
      return;
    if (auto *edit = dynamic_cast<wxui::Edit *>(mgr_->FindControl(name))) {
      edit->SetReadOnly(true);
      return;
    }
    if (auto *edit = dynamic_cast<wxui::RichEdit *>(mgr_->FindControl(name)))
      edit->SetReadOnly(true);
  }

  void SetStatus(const std::string &text, bool failed = false) {
    if (!mgr_)
      return;
    if (auto *status = mgr_->FindControl("cookieEditorStatusText")) {
      status->SetAttribute("textcolor", failed ? "#FFFF6B6B" : "#FFD8D8D8");
      status->SetText(text);
    }
  }

  template <class Fn> void BindButton(const std::string &name, Fn fn) {
    if (!mgr_)
      return;
    if (auto *button = mgr_->FindControl(name)) {
      button->Bind("click",
                   [fn = std::move(fn)](const wxui::NotifyEvent &) { fn(); });
    }
  }

  void BindActionButton(const std::string &name, Action action,
                        std::size_t index) {
    if (!mgr_ || index >= actionButtons_.size())
      return;
    actionButtons_[index] = mgr_->FindControl(name);
    if (actionButtons_[index]) {
      actionButtons_[index]->Bind(
          "click", [this, action](const wxui::NotifyEvent &) {
            RunAction(action);
          });
    }
  }

  void SetBusy(bool busy, const std::string &status) {
    busy_ = busy;
    SetStatus(status);
    UpdateEnabledState();
  }

  void UpdateEnabledState() {
    const bool idle = !busy_;
    for (auto *button : actionButtons_) {
      if (button)
        button->SetEnabled(idle);
    }
    if (actionButtons_[2]) {
      actionButtons_[2]->SetEnabled(
          idle && selectedHistoryIndex_ >= 0 &&
          selectedHistoryIndex_ < static_cast<int>(history_.size()));
    }
    if (historyList_)
      historyList_->SetEnabled(idle && !history_.empty());
  }

  void RebuildHistoryList() {
    if (!historyList_)
      return;
    historyList_->ClearItems();
    for (const auto &entry : history_) {
      historyList_->AppendTextItemUtf8(
          {entry.savedAt.empty() ? "-" : entry.savedAt,
           entry.historyId.empty() ? "-" : entry.historyId,
           entry.size.empty() ? "-" : entry.size,
           entry.profile.empty() ? "-" : entry.profile,
           entry.md5.empty() ? "-" : entry.md5},
          28);
    }
    selectedHistoryIndex_ = history_.empty() ? -1 : 0;
    if (selectedHistoryIndex_ >= 0)
      historyList_->SelectItem(selectedHistoryIndex_, false);
  }

  void OnHistoryLoaded(BroSDK::Result result) {
    busy_ = false;
    std::string errorMessage;
    if (!result.ok ||
        !ParseCookieHistoryResponse(result.response.Utf8(), &history_,
                                    &errorMessage)) {
      history_.clear();
      RebuildHistoryList();
      if (!result.ok) {
        const std::string sdkError = BroSDK::ErrorString(result.code).Utf8();
        errorMessage = Format("GetCookieHistory 失败 (code={}): {}", result.code,
                              StringFromUtf8(sdkError.empty()
                                                 ? "SDK 调用失败"
                                                 : sdkError))
                           .Utf8();
      }
      SetStatus(errorMessage, true);
      UpdateEnabledState();
      return;
    }

    RebuildHistoryList();
    SetStatus(Format("已加载 {} 条 Cookie 历史。",
                     static_cast<int>(history_.size()))
                  .Utf8());
    UpdateEnabledState();
  }

  void OnHistorySelected(int rowIndex) {
    if (rowIndex < 0 || rowIndex >= static_cast<int>(history_.size()))
      return;
    selectedHistoryIndex_ = rowIndex;
    SetStatus(Format("已选择历史 ID {}。",
                     StringFromUtf8(history_[static_cast<std::size_t>(rowIndex)]
                                        .historyId))
                  .Utf8());
    UpdateEnabledState();
  }

  void RunAction(Action action) {
    if (busy_)
      return;

    std::string request;
    std::string errorMessage;
    std::size_t cookieCount = 0;
    if (action == Action::GetLocal) {
      request = BuildCookieEnvRequestJson(envId_);
    } else if (action == Action::GetRemote) {
      if (selectedHistoryIndex_ < 0 ||
          selectedHistoryIndex_ >= static_cast<int>(history_.size())) {
        SetStatus("请先选择一条 Cookie 历史记录。", true);
        return;
      }
      if (!BuildCookieRemoteRequestJson(
              history_[static_cast<std::size_t>(selectedHistoryIndex_)],
              envId_, &request, &errorMessage)) {
        SetStatus(errorMessage, true);
        return;
      }
    } else if (action == Action::HealthCheck) {
      const std::string cookiesJson =
          GetRichEditValueUtf8(mgr_, "cookieEditorJson");
      if (!BuildCookieHealthRequestJson(cookiesJson, &request, &cookieCount,
                                        &errorMessage)) {
        SetStatus(errorMessage, true);
        return;
      }
    } else {
      const std::string cookiesJson =
          GetRichEditValueUtf8(mgr_, "cookieEditorJson");
      if (!BuildCookieSetRequestJson(envId_, cookiesJson, &request,
                                     &cookieCount, &errorMessage)) {
        SetStatus(errorMessage, true);
        return;
      }
    }

    const std::string actionName = ActionName(action);
    SetBusy(true, actionName + " 正在执行...");
    auto alive = alive_;
    std::thread([this, alive, action, request = std::move(request),
                 cookieCount] {
      BroSDK::Result result;
      bool called = false;
      switch (action) {
      case Action::GetLocal:
        called = BroSDK::Get().GetCookiesLocal(request, &result);
        break;
      case Action::SetLocal:
        called = BroSDK::Get().SetCookiesLocal(request, &result);
        break;
      case Action::GetRemote:
        called = BroSDK::Get().GetCookiesRemote(request, &result);
        break;
      case Action::SetRemote:
        called = BroSDK::Get().SetCookiesRemote(request, &result);
        break;
      case Action::HealthCheck:
        called = BroSDK::Get().CheckCookiesHealth(request, &result);
        break;
      }
      if (!called && result.message.empty()) {
        result.ok = false;
        result.message = "BroSDK Cookie 调用失败。";
      }
      wxTheApp->CallAfter(
          [this, alive, action, cookieCount,
           result = std::move(result)]() mutable {
            if (!alive || !alive->load())
              return;
            OnActionCompleted(action, cookieCount, std::move(result));
          });
    }).detach();
  }

  void OnActionCompleted(Action action, std::size_t requestedCookieCount,
                         BroSDK::Result result) {
    busy_ = false;
    const std::string actionName = ActionName(action);
    if (!result.ok) {
      const std::string sdkError = BroSDK::ErrorString(result.code).Utf8();
      const std::string resultMessage = result.message.Utf8();
      const std::string errorDetail =
          action == Action::HealthCheck && !resultMessage.empty()
              ? resultMessage
              : (sdkError.empty() ? "SDK 调用失败" : sdkError);
      SetStatus(Format("{} 失败 (code={}): {}", StringFromUtf8(actionName),
                       result.code, StringFromUtf8(errorDetail))
                    .Utf8(),
                true);
      UpdateEnabledState();
      return;
    }

    if (action == Action::HealthCheck) {
      rapidjson::Document health;
      const std::string response = result.response.Utf8();
      if (!ParseJsonDocument(response, health) ||
          (!health.IsObject() && !health.IsArray())) {
        SetStatus("Cookie 健康检查返回的不是有效 JSON。", true);
        UpdateEnabledState();
        return;
      }
      const std::string prettyResult = JsonToString(health, true);
      SetStatus(Format("Cookie 健康检查完成，共扫描 {} 条 Cookie。",
                       static_cast<int>(requestedCookieCount))
                    .Utf8());
      UpdateEnabledState();
      CookieHealthResultDialog dialog(this, prettyResult,
                                      requestedCookieCount);
      dialog.ShowModal();
      return;
    }

    if (action == Action::GetLocal || action == Action::GetRemote) {
      std::string cookiesJson;
      std::size_t cookieCount = 0;
      if (!NormalizeCookieArrayJson(result.response.Utf8(), &cookiesJson,
                                    &cookieCount)) {
        SetStatus(actionName + " 返回的不是 Cookie JSON 数组。", true);
        if (!result.response.empty()) {
          SetRichEditValueUtf8(mgr_, "cookieEditorJson",
                               PrettyJsonOrRaw(result.response.Utf8()));
        }
        UpdateEnabledState();
        return;
      }
      SetRichEditValueUtf8(mgr_, "cookieEditorJson", cookiesJson);
      SetStatus(Format("{} 完成，加载 {} 条 Cookie。",
                       StringFromUtf8(actionName),
                       static_cast<int>(cookieCount))
                    .Utf8());
    } else {
      SetStatus(Format("{} 完成，写入 {} 条 Cookie。",
                       StringFromUtf8(actionName),
                       static_cast<int>(requestedCookieCount))
                    .Utf8());
    }
    UpdateEnabledState();
  }

  std::string envId_;
  std::string name_;
  std::vector<CookieHistoryEntry> history_;
  int selectedHistoryIndex_ = -1;
  bool historyLoadStarted_ = false;
  bool busy_ = false;
  wxui::UIManager *mgr_ = nullptr;
  wxui::List *historyList_ = nullptr;
  std::array<wxui::Control *, 5> actionButtons_{};
  std::shared_ptr<std::atomic_bool> alive_ =
      std::make_shared<std::atomic_bool>(true);
};

struct EnvironmentPage {
  std::vector<EnvironmentRow> rows;
  int currentPage = 1;
  int pageSize = kEnvironmentListPageSize;
  int total = 0;
  bool hasCurrentPage = false;
  bool hasTotal = false;
  bool hasEnvironmentArray = false;
  bool hasEmptyPagePayload = false;
};

std::string JsonValueToDisplayString(const rapidjson::Value &value) {
  if (value.IsString()) {
    return {value.GetString(), value.GetStringLength()};
  }
  if (value.IsInt64())
    return std::to_string(value.GetInt64());
  if (value.IsUint64())
    return std::to_string(value.GetUint64());
  if (value.IsInt())
    return std::to_string(value.GetInt());
  if (value.IsUint())
    return std::to_string(value.GetUint());
  if (value.IsBool())
    return value.GetBool() ? "true" : "false";
  return {};
}

int JsonValueToInt(const rapidjson::Value &value, int fallback = 0) {
  if (value.IsInt())
    return value.GetInt();
  if (value.IsUint())
    return static_cast<int>(value.GetUint());
  if (value.IsInt64())
    return static_cast<int>(value.GetInt64());
  if (value.IsUint64())
    return static_cast<int>(value.GetUint64());
  if (value.IsString()) {
    try {
      return std::stoi(std::string(value.GetString(), value.GetStringLength()));
    } catch (...) {
      return fallback;
    }
  }
  return fallback;
}

const rapidjson::Value *FindMember(const rapidjson::Value &object,
                                   std::initializer_list<const char *> names) {
  if (!object.IsObject())
    return nullptr;
  for (const char *name : names) {
    const auto it = object.FindMember(name);
    if (it != object.MemberEnd())
      return &it->value;
  }
  return nullptr;
}

std::string FindDisplayField(const rapidjson::Value &object,
                             std::initializer_list<const char *> names) {
  if (const auto *value = FindMember(object, names)) {
    return JsonValueToDisplayString(*value);
  }
  return {};
}

void SetJsonMember(rapidjson::Value &object, const char *name,
                   const rapidjson::Value &value,
                   rapidjson::Document::AllocatorType &allocator) {
  if (object.HasMember(name)) {
    object.RemoveMember(name);
  }
  object.AddMember(rapidjson::Value(name, allocator),
                   rapidjson::Value(value, allocator), allocator);
}

void CopyFirstJsonMember(rapidjson::Value &target, const char *targetName,
                         const rapidjson::Value &source,
                         std::initializer_list<const char *> sourceNames,
                         rapidjson::Document::AllocatorType &allocator) {
  if (const auto *value = FindMember(source, sourceNames)) {
    SetJsonMember(target, targetName, *value, allocator);
  }
}

void MergeJsonObjectMembers(rapidjson::Value &target,
                            const rapidjson::Value &source,
                            rapidjson::Document::AllocatorType &allocator) {
  if (!target.IsObject() || !source.IsObject()) {
    return;
  }
  for (auto it = source.MemberBegin(); it != source.MemberEnd(); ++it) {
    const std::string name(it->name.GetString(), it->name.GetStringLength());
    SetJsonMember(target, name.c_str(), it->value, allocator);
  }
}

bool HasEnvironmentIdMember(const rapidjson::Value &value) {
  return FindMember(value, {"envId", "envID", "environmentId", "id"}) !=
         nullptr;
}

const rapidjson::Value *
FindEnvironmentObject(const rapidjson::Value &value, int depth = 0) {
  if (depth > 5)
    return nullptr;
  if (value.IsObject()) {
    if (HasEnvironmentIdMember(value)) {
      return &value;
    }
    for (const char *name : {"data", "result", "payload", "env",
                             "environment"}) {
      const auto it = value.FindMember(name);
      if (it != value.MemberEnd()) {
        if (const auto *found =
                FindEnvironmentObject(it->value, depth + 1)) {
          return found;
        }
      }
    }
    for (auto it = value.MemberBegin(); it != value.MemberEnd(); ++it) {
      if (const auto *found = FindEnvironmentObject(it->value, depth + 1)) {
        return found;
      }
    }
    return nullptr;
  }
  if (!value.IsArray())
    return nullptr;
  for (const auto &item : value.GetArray()) {
    if (const auto *found = FindEnvironmentObject(item, depth + 1)) {
      return found;
    }
  }
  return nullptr;
}

void SetJsonMemberIfMissing(rapidjson::Value &object, const char *name,
                            const rapidjson::Value &value,
                            rapidjson::Document::AllocatorType &allocator) {
  if (!object.IsObject() || object.HasMember(name))
    return;
  object.AddMember(rapidjson::Value(name, allocator),
                   rapidjson::Value(value, allocator), allocator);
}

void MergeMissingJsonObjectMembers(
    rapidjson::Value &target, const rapidjson::Value &source,
    rapidjson::Document::AllocatorType &allocator) {
  if (!target.IsObject() || !source.IsObject()) {
    return;
  }
  for (auto it = source.MemberBegin(); it != source.MemberEnd(); ++it) {
    const std::string name(it->name.GetString(), it->name.GetStringLength());
    SetJsonMemberIfMissing(target, name.c_str(), it->value, allocator);
  }
}

std::string BuildCreatedEnvironmentJson(const std::string &envId,
                                        const std::string &request,
                                        const std::string &response) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();

  rapidjson::Document responseDoc;
  if (ParseJsonDocument(response, responseDoc)) {
    if (const auto *environment = FindEnvironmentObject(responseDoc)) {
      doc.CopyFrom(*environment, allocator);
    }
  }

  rapidjson::Document requestDoc;
  if (ParseJsonDocument(request, requestDoc) && requestDoc.IsObject()) {
    MergeMissingJsonObjectMembers(doc, requestDoc, allocator);
  }

  SetStringMember(doc, "envId", envId, allocator);
  return JsonToString(doc, true);
}

std::string BuildEnvUpdateRequestJsonFromEnvironment(
    const std::string &envId, const std::string &environmentJson) {
  const std::string defaults = BuildEnvUpdateRequestJson(envId);
  rapidjson::Document doc;
  if (!ParseJsonDocument(defaults, doc) || !doc.IsObject()) {
    return defaults;
  }

  rapidjson::Document source;
  if (!ParseJsonDocument(environmentJson, source) || !source.IsObject()) {
    return defaults;
  }

  auto &allocator = doc.GetAllocator();
  CopyFirstJsonMember(doc, "serial", source, {"serial"}, allocator);
  CopyFirstJsonMember(doc, "envName", source,
                      {"envName", "name", "environmentName", "title",
                       "profileName"},
                      allocator);
  CopyFirstJsonMember(doc, "remark", source,
                      {"remark", "remarks", "note", "description"},
                      allocator);
  CopyFirstJsonMember(doc, "customerId", source,
                      {"customerId", "groupId", "groupName", "owner",
                       "account"},
                      allocator);
  CopyFirstJsonMember(doc, "proxy", source, {"proxy", "proxyUrl"},
                      allocator);
  CopyFirstJsonMember(doc, "bridgeProxy", source, {"bridgeProxy"},
                      allocator);

  if (!doc.HasMember("finger") || !doc["finger"].IsObject()) {
    if (doc.HasMember("finger")) {
      doc.RemoveMember("finger");
    }
    doc.AddMember("finger", BuildDefaultEnvUpdateFinger(allocator), allocator);
  }
  if (const auto *finger = FindMember(source, {"finger", "fingerprint"});
      finger && finger->IsObject()) {
    MergeJsonObjectMembers(doc["finger"], *finger, allocator);
  }
  CopyFirstJsonMember(doc["finger"], "kernel", source,
                      {"kernel", "browserKernel", "kernelType",
                       "browserType", "core", "coreType"},
                      allocator);
  CopyFirstJsonMember(doc["finger"], "kernelVersion", source,
                      {"kernelVersion", "browserVersion", "brwVersion",
                       "coreVersion", "uaVersion", "version"},
                      allocator);

  std::string resolvedEnvId = envId;
  if (resolvedEnvId.empty()) {
    if (const auto *sourceEnvId =
            FindMember(source, {"envId", "envID", "environmentId", "id"})) {
      resolvedEnvId = JsonScalarToString(*sourceEnvId);
    }
  }
  SetStringMember(doc, "envId", resolvedEnvId, allocator);
  return JsonToString(doc, true);
}

std::string CompactJsonOrRaw(const std::string &json) {
  rapidjson::Document doc;
  if (!ParseJsonDocument(json, doc)) {
    return json;
  }
  return JsonToString(doc, false);
}

bool JsonEquivalent(const std::string &lhs, const std::string &rhs) {
  rapidjson::Document lhsDoc;
  rapidjson::Document rhsDoc;
  if (!ParseJsonDocument(lhs, lhsDoc) || !ParseJsonDocument(rhs, rhsDoc)) {
    return TrimUtf8(lhs) == TrimUtf8(rhs);
  }
  return JsonToString(lhsDoc, false) == JsonToString(rhsDoc, false);
}

std::string JsonStringArray(const std::vector<std::string> &values,
                            bool pretty) {
  rapidjson::Document doc(rapidjson::kArrayType);
  auto &allocator = doc.GetAllocator();
  for (const auto &value : values) {
    doc.PushBack(rapidjson::Value(
                     value.c_str(),
                     static_cast<rapidjson::SizeType>(value.size()), allocator),
                 allocator);
  }
  return JsonToString(doc, pretty);
}

std::vector<std::string> ReadUrlStringArray(const rapidjson::Value &value) {
  std::vector<std::string> urls;
  if (!value.IsArray())
    return urls;
  for (const auto &item : value.GetArray()) {
    if (!item.IsString())
      continue;
    std::string url(item.GetString(), item.GetStringLength());
    url = TrimUtf8(std::move(url));
    if (url.empty() || !IsAllowedValidationUrl(url))
      continue;
    if (std::find(urls.begin(), urls.end(), url) == urls.end())
      urls.push_back(std::move(url));
  }
  return urls;
}

bool IsLegacyDefaultUrlArray(const std::vector<std::string> &urls) {
  return urls.size() == 1 && urls.front() == kLegacyDefaultBrowserOpenUrl;
}

std::string NormalizeBrowserOpenDefaultUrl(std::string url) {
  url = TrimUtf8(std::move(url));
  if (url.empty() || url == kLegacyDefaultBrowserOpenUrl ||
      !IsAllowedValidationUrl(url)) {
    return kDefaultBrowserOpenUrl;
  }
  return url;
}

std::vector<std::string> NormalizeBrowserOpenUrls(
    std::vector<std::string> urls, const std::string &defaultUrl) {
  const std::string fallback = NormalizeBrowserOpenDefaultUrl(defaultUrl);
  if (urls.empty() || IsLegacyDefaultUrlArray(urls))
    return {fallback};
  return urls;
}

struct OpenEnvironmentValues {
  std::string envId;
  std::string envDataCompactJson;
  std::string remark;
  std::string proxy;
  std::string bridgeProxy;
  std::string forward;
  std::string bridge;
  std::string argsJson;
  std::string urlsJson;
  std::string yunConfigJson;
  std::string configJson;
  std::string extensionsJson;
  std::string cookiesJson;
  std::string requestJson;
  std::string cachedRequestJson;
  bool requestCacheUpdated = false;
  bool extensionsEnabled = false;
  bool cookiesEnabled = false;
};

bool ValidateBrowserOpenRequestStructure(const std::string &json,
                                         std::string *errorMessage) {
  rapidjson::Document doc;
  if (!ParseJsonDocument(json, doc) || !doc.IsObject()) {
    if (errorMessage)
      *errorMessage = "BrowserOpen 请求 JSON 顶层必须是对象。";
    return false;
  }

  const auto envs = doc.FindMember("envs");
  if (envs == doc.MemberEnd() || !envs->value.IsArray() ||
      envs->value.Empty()) {
    if (errorMessage)
      *errorMessage = "BrowserOpen 请求必须包含非空 envs 数组。";
    return false;
  }

  const rapidjson::Value &env = envs->value[0];
  if (!env.IsObject()) {
    if (errorMessage)
      *errorMessage = "BrowserOpen 请求 envs[0] 必须是对象。";
    return false;
  }

  const auto envId = env.FindMember("envId");
  const std::string envIdText =
      envId == env.MemberEnd() ? std::string{} : JsonScalarToString(envId->value);
  if (!IsSafeEnvId(envIdText)) {
    if (errorMessage)
      *errorMessage = "BrowserOpen 请求 envs[0].envId 无效。";
    return false;
  }

  auto requireArray = [&](const char *name, bool required) {
    const auto it = env.FindMember(name);
    if (it == env.MemberEnd()) {
      if (!required)
        return true;
      if (errorMessage)
        *errorMessage = Format("BrowserOpen 请求 envs[0].{} 必须存在。", name).Utf8();
      return false;
    }
    if (!it->value.IsArray()) {
      if (errorMessage)
        *errorMessage =
            Format("BrowserOpen 请求 envs[0].{} 必须是 JSON 数组。", name).Utf8();
      return false;
    }
    return true;
  };
  auto requireObject = [&](const char *name, bool required) {
    const auto it = env.FindMember(name);
    if (it == env.MemberEnd()) {
      if (!required)
        return true;
      if (errorMessage)
        *errorMessage = Format("BrowserOpen 请求 envs[0].{} 必须存在。", name).Utf8();
      return false;
    }
    if (!it->value.IsObject()) {
      if (errorMessage)
        *errorMessage =
            Format("BrowserOpen 请求 envs[0].{} 必须是 JSON 对象。", name).Utf8();
      return false;
    }
    return true;
  };

  const auto forward = env.FindMember("forward");
  if (forward != env.MemberEnd() && !forward->value.IsString()) {
    if (errorMessage)
      *errorMessage = "BrowserOpen 请求 envs[0].forward 必须是字符串。";
    return false;
  }

  const auto bridge = env.FindMember("bridge");
  if (bridge != env.MemberEnd() && !bridge->value.IsString()) {
    if (errorMessage)
      *errorMessage =
          "BrowserOpen request envs[0].bridge must be a string.";
    return false;
  }
  const auto bridgeProxy = env.FindMember("bridgeProxy");
  if (bridgeProxy != env.MemberEnd() && !bridgeProxy->value.IsString()) {
    if (errorMessage)
      *errorMessage =
          "BrowserOpen request envs[0].bridgeProxy must be a string.";
    return false;
  }

  if (!requireArray("args", true) || !requireArray("urls", true) ||
      !requireObject("yunConfig", true) ||
      !requireObject("config", true) ||
      !requireArray("extensions", false) ||
      !requireArray("cookies", false)) {
    return false;
  }

  return true;
}

bool ApplyBrowserOpenRequestJsonToValues(const std::string &json,
                                         OpenEnvironmentValues *values) {
  if (!values)
    return false;
  std::string errorMessage;
  if (!ValidateBrowserOpenRequestStructure(json, &errorMessage)) {
    return false;
  }

  rapidjson::Document doc;
  if (!ParseJsonDocument(json, doc) || !doc.IsObject())
    return false;
  const rapidjson::Value &env = doc["envs"][0];

  if (values->envId.empty()) {
    values->envId = JsonScalarToString(env["envId"]);
  }
  if (const auto forward = env.FindMember("forward");
      forward != env.MemberEnd() && forward->value.IsString()) {
    values->forward =
        std::string(forward->value.GetString(), forward->value.GetStringLength());
  } else {
    values->forward.clear();
  }
  if (const auto bridge = env.FindMember("bridge");
      bridge != env.MemberEnd() && bridge->value.IsString()) {
    values->bridge =
        std::string(bridge->value.GetString(), bridge->value.GetStringLength());
  } else {
    values->bridge.clear();
  }
  if (const auto args = env.FindMember("args");
      args != env.MemberEnd() && args->value.IsArray()) {
    values->argsJson = JsonToString(args->value, true);
  }
  if (const auto urls = env.FindMember("urls");
      urls != env.MemberEnd() && urls->value.IsArray()) {
    values->urlsJson =
        JsonStringArray(NormalizeBrowserOpenUrls(
                            ReadUrlStringArray(urls->value),
                            kDefaultBrowserOpenUrl),
                        true);
  }
  if (const auto yunConfig = env.FindMember("yunConfig");
      yunConfig != env.MemberEnd() && yunConfig->value.IsObject()) {
    values->yunConfigJson = JsonToString(yunConfig->value, true);
  }
  if (const auto config = env.FindMember("config");
      config != env.MemberEnd() && config->value.IsObject()) {
    values->configJson = JsonToString(config->value, true);
  }
  if (const auto extensions = env.FindMember("extensions");
      extensions != env.MemberEnd() && extensions->value.IsArray()) {
    values->extensionsJson = JsonToString(extensions->value, true);
    values->extensionsEnabled = true;
  } else {
    values->extensionsEnabled = false;
  }
  // BrowserOpen Cookie injection is one-shot. Historical request caches may
  // still contain it, but loading a dialog must not silently replay it.
  values->cookiesEnabled = false;
  values->requestJson.clear();
  return true;
}

std::string BuildBrowserOpenRequestCacheJson(const std::string &requestJson) {
  rapidjson::Document doc;
  if (!ParseJsonDocument(requestJson, doc) || !doc.IsObject())
    return requestJson;
  const auto envs = doc.FindMember("envs");
  if (envs == doc.MemberEnd() || !envs->value.IsArray())
    return requestJson;
  for (auto &env : envs->value.GetArray()) {
    if (env.IsObject())
      env.RemoveMember("cookies");
  }
  return JsonToString(doc, true);
}

void ApplyCachedOpenEnvironmentValues(OpenEnvironmentValues *values) {
  if (!values || values->envId.empty())
    return;

  std::string dbError;
  const auto cached =
      AppDatabase::Get().GetEnvironmentOpenRequest(values->envId, &dbError);
  if (cached && ApplyBrowserOpenRequestJsonToValues(*cached, values)) {
    values->cachedRequestJson = *cached;
  }
}

bool SaveOpenEnvironmentRequestCache(const std::string &envId,
                                     const std::string &requestJson,
                                     std::string *errorMessage,
                                     bool *changed = nullptr) {
  if (changed) {
    *changed = false;
  }
  if (!ValidateBrowserOpenRequestStructure(requestJson, errorMessage)) {
    return false;
  }

  const std::string requestEnvId = ExtractEnvIdFromJson(requestJson);
  const std::string storageEnvId = envId.empty() ? requestEnvId : envId;
  if (!IsSafeEnvId(storageEnvId)) {
    if (errorMessage)
      *errorMessage = "BrowserOpen request cache failed: invalid envId.";
    return false;
  }

  const std::string cacheRequestJson =
      BuildBrowserOpenRequestCacheJson(requestJson);
  std::string dbError;
  const auto cached =
      AppDatabase::Get().GetEnvironmentOpenRequest(storageEnvId, &dbError);
  if (cached && JsonEquivalent(*cached, cacheRequestJson)) {
    return true;
  }
  dbError.clear();
  if (!AppDatabase::Get().SaveEnvironmentOpenRequest(
          storageEnvId, cacheRequestJson, &dbError)) {
    if (errorMessage)
      *errorMessage = "BrowserOpen 请求缓存失败: " + dbError;
    return false;
  }
  if (changed) {
    *changed = true;
  }
  return true;
}

std::string ExtractOpenEnvironmentBridgeProxy(const std::string &dataJson) {
  rapidjson::Document doc;
  if (!ParseJsonDocument(dataJson, doc) || !doc.IsObject())
    return {};
  return FindDisplayField(doc, {"bridgeProxy", "bridge_proxy", "jumpProxy",
                                "jump_proxy", "proxyBridge",
                                "proxy_bridge"});
}

OpenEnvironmentValues
BuildOpenEnvironmentValues(const std::string &envId,
                           const std::string &dataJson,
                           const std::string &defaultUrl) {
  OpenEnvironmentValues values;
  values.envId = envId;
  values.envDataCompactJson = CompactJsonOrRaw(dataJson);
  values.argsJson =
      JsonStringArray({"--no-first-run", "--no-default-browser-check"}, true);
  values.urlsJson = JsonStringArray({}, true);
  values.yunConfigJson = "{}";
  values.configJson = "{}";
  values.extensionsJson = "[]";
  values.cookiesJson = "[]";
  std::string dbError;
  if (const auto remark =
          AppDatabase::Get().GetEnvironmentRemark(envId, &dbError)) {
    values.remark = *remark;
  }

  rapidjson::Document doc;
  if (ParseJsonDocument(dataJson, doc) && doc.IsObject()) {
    values.proxy = FindDisplayField(doc, {"proxy"});
    values.bridgeProxy = ExtractOpenEnvironmentBridgeProxy(dataJson);
    values.forward = FindDisplayField(doc, {"forward"});
    values.bridge = FindDisplayField(doc, {"bridge"});
    if (const auto *urls = FindMember(doc, {"urls"})) {
      values.urlsJson =
          JsonStringArray(NormalizeBrowserOpenUrls(ReadUrlStringArray(*urls),
                                                   defaultUrl),
                          true);
    }
    if (const auto *yunConfig = FindMember(doc, {"yunConfig", "yun_config"})) {
      if (yunConfig->IsObject())
        values.yunConfigJson = JsonToString(*yunConfig, true);
    } else if (const auto *topicConfig = FindMember(doc, {"topicConfig"})) {
      if (topicConfig->IsObject()) {
        values.yunConfigJson = JsonToString(*topicConfig, true);
      }
    }
    if (const auto *config = FindMember(doc, {"config"})) {
      if (config->IsObject())
        values.configJson = JsonToString(*config, true);
    }
    if (const auto *extensions = FindMember(doc, {"extensions"})) {
      if (extensions->IsArray())
        values.extensionsJson = JsonToString(*extensions, true);
    }
    if (const auto *cookies = FindMember(doc, {"cookies"})) {
      if (cookies->IsArray())
        values.cookiesJson = JsonToString(*cookies, true);
    }
  }

  rapidjson::Document urlsDoc;
  std::vector<std::string> urls;
  if (ParseJsonDocument(values.urlsJson, urlsDoc) && urlsDoc.IsArray())
    urls = ReadUrlStringArray(urlsDoc);
  values.urlsJson =
      JsonStringArray(NormalizeBrowserOpenUrls(std::move(urls), defaultUrl),
                      true);
  ApplyCachedOpenEnvironmentValues(&values);
  return values;
}

enum class BatchOpenJsonShape { Array, Object };

bool AddBatchOpenJsonMember(rapidjson::Value &env,
                            rapidjson::Document::AllocatorType &allocator,
                            const char *name, const std::string &json,
                            BatchOpenJsonShape shape) {
  std::string raw = TrimUtf8(json);
  if (raw.empty()) {
    raw = shape == BatchOpenJsonShape::Array ? "[]" : "{}";
  }

  rapidjson::Document parsed;
  if (!ParseJsonDocument(raw, parsed, &raw))
    return false;
  if (shape == BatchOpenJsonShape::Array && !parsed.IsArray())
    return false;
  if (shape == BatchOpenJsonShape::Object && !parsed.IsObject())
    return false;

  if (std::string_view(name) == "args") {
    NormalizeJsonArrayStrings(parsed, parsed.GetAllocator(),
                              NormalizeCommandArgText);
  }

  rapidjson::Value copied;
  copied.CopyFrom(parsed, allocator);
  env.AddMember(rapidjson::Value(name, allocator), copied, allocator);
  return true;
}

bool CopyCachedBrowserOpenEnv(const std::string &envId,
                              const std::string &requestJson,
                              rapidjson::Document::AllocatorType &allocator,
                              rapidjson::Value *out) {
  if (!out)
    return false;

  rapidjson::Document doc;
  if (!ParseJsonDocument(requestJson, doc) || !doc.IsObject())
    return false;
  const auto envs = doc.FindMember("envs");
  if (envs == doc.MemberEnd() || !envs->value.IsArray() ||
      envs->value.Empty() || !envs->value[0].IsObject()) {
    return false;
  }

  out->SetObject();
  out->CopyFrom(envs->value[0], allocator);
  SetStringMember(*out, "envId", envId, allocator);
  out->RemoveMember("cookies");
  if (const auto urls = out->FindMember("urls");
      urls != out->MemberEnd() && urls->value.IsArray()) {
    rapidjson::Value normalizedUrls(rapidjson::kArrayType);
    for (const auto &url : NormalizeBrowserOpenUrls(
             ReadUrlStringArray(urls->value), kDefaultBrowserOpenUrl)) {
      normalizedUrls.PushBack(
          rapidjson::Value(url.c_str(),
                           static_cast<rapidjson::SizeType>(url.size()),
                           allocator),
          allocator);
    }
    urls->value = std::move(normalizedUrls);
  }
  if (out->FindMember("bridgeProxy") != out->MemberEnd()) {
    out->RemoveMember("bridgeProxy");
  }
  if (out->FindMember("yunConfig") == out->MemberEnd()) {
    out->AddMember(rapidjson::Value("yunConfig", allocator),
                   rapidjson::Value(rapidjson::kObjectType), allocator);
  }
  if (out->FindMember("config") == out->MemberEnd()) {
    out->AddMember(rapidjson::Value("config", allocator),
                   rapidjson::Value(rapidjson::kObjectType), allocator);
  }
  return true;
}

bool BuildBatchOpenEnvFromValues(const OpenEnvironmentValues &values,
                                 rapidjson::Document::AllocatorType &allocator,
                                 rapidjson::Value *out) {
  if (!out || !IsSafeEnvId(values.envId))
    return false;

  rapidjson::Value env(rapidjson::kObjectType);
  AddStringMember(env, "envId", values.envId, allocator);
  AddStringMember(env, "forward", values.forward, allocator);
  if (!TrimUtf8(values.bridge).empty()) {
    AddStringMember(env, "bridge", values.bridge, allocator);
  }

  if (!AddBatchOpenJsonMember(env, allocator, "args", values.argsJson,
                              BatchOpenJsonShape::Array) ||
      !AddBatchOpenJsonMember(env, allocator, "urls", values.urlsJson,
                              BatchOpenJsonShape::Array) ||
      !AddBatchOpenJsonMember(env, allocator, "yunConfig",
                              values.yunConfigJson,
                              BatchOpenJsonShape::Object) ||
      !AddBatchOpenJsonMember(env, allocator, "config", values.configJson,
                              BatchOpenJsonShape::Object)) {
    return false;
  }
  if (values.extensionsEnabled &&
      !AddBatchOpenJsonMember(env, allocator, "extensions",
                              values.extensionsJson,
                              BatchOpenJsonShape::Array)) {
    return false;
  }
  if (values.cookiesEnabled &&
      !AddBatchOpenJsonMember(env, allocator, "cookies", values.cookiesJson,
                              BatchOpenJsonShape::Array)) {
    return false;
  }

  *out = std::move(env);
  return true;
}

std::string BuildEnvironmentListBatchOpenRequestJson(
    const std::vector<std::string> &envIds,
    const std::unordered_map<std::string, std::string> &envDataById,
    const std::string &defaultUrl) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  rapidjson::Value envs(rapidjson::kArrayType);

  for (const auto &envIdText : envIds) {
    const std::string envId = TrimUtf8(envIdText);
    if (!IsSafeEnvId(envId))
      continue;

    rapidjson::Value env(rapidjson::kObjectType);
    const auto dataIt = envDataById.find(envId);
    const std::string dataJson =
        dataIt == envDataById.end() ? std::string{} : dataIt->second;
    std::string dbError;
    const auto cached =
        AppDatabase::Get().GetEnvironmentOpenRequest(envId, &dbError);
    const bool copiedCached =
        cached && CopyCachedBrowserOpenEnv(envId, *cached, allocator, &env);

    if (!copiedCached) {
      const OpenEnvironmentValues values =
          BuildOpenEnvironmentValues(envId, dataJson, defaultUrl);
      if (!BuildBatchOpenEnvFromValues(values, allocator, &env))
        continue;
    }

    envs.PushBack(env, allocator);
  }

  doc.AddMember("envs", envs, allocator);
  return JsonToString(doc, true);
}

wxui::DialogSpec MakeOpenEnvironmentDialogSpec() {
  wxui::DialogSpec spec;
  spec.name = "openEnvironment";
  spec.title = LocalizedCopy("打开环境", "開啟環境", "Open Environment");
  spec.xml = "environment_open.xml";
  spec.size = wxSize(920, 760);
  spec.center = false;
  return spec;
}

class OpenEnvironmentDialog final : public wxui::Dialog {
public:
  OpenEnvironmentDialog(wxWindow *parent, OpenEnvironmentValues values)
      : wxui::Dialog(parent, MakeOpenEnvironmentDialogSpec(), wxID_ANY,
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
        values_(std::move(values)) {
    ResourceBundle::ApplyAppIcon(this);
    FontManager::ApplyToWindow(this);
    BuildLayout();
    CentreOnParent();
  }

  [[nodiscard]] const OpenEnvironmentValues &values() const {
    return values_;
  }

private:
  enum class JsonShape { Array, Object };

  void BuildLayout() {
    mgr_ = EnsureUiManager();

    std::string contentError;
    if (!wxui::LoadUiContent(mgr_, ResourceBundle::ResourceRoot(),
                             ResourceBundle::LoadBinary, "environment_open.xml",
                             &contentError)) {
      wxLogError("OpenEnvironmentDialog: %s", contentError.c_str());
    }
    FontManager::ApplyToWindow(mgr_);

    const std::string title =
        LocalizedCopy("打开环境", "開啟環境", "Open Environment");
    SetTitle(wxui::Utf8ToWxString(title));
    SetText("openEnvTitle", title);
    SetText("openEnvHint",
            LocalizedCopy(
                "确认打开参数后，将调用 BrowserOpen。",
                "確認開啟參數後，將呼叫 BrowserOpen。",
                "BrowserOpen will be called after confirming parameters."));
    SetText("btnOpenEnvCancel", LocalizedCopy("取消", "取消", "Cancel"));
    SetText("btnOpenEnvApply",
            LocalizedCopy("打开环境", "開啟環境", "Open Environment"));

    SetText("btnOpenEnvValidateJson",
            LocalizedCopy("验证 JSON", "驗證 JSON", "Validate JSON"));

    SetEditValueUtf8(mgr_, "openEnvDataCompact", values_.envDataCompactJson);
    SetEditValueUtf8(mgr_, "openEnvEnvId", values_.envId);
    SetEditValueUtf8(mgr_, "openEnvRemark", values_.remark);
    SetEditValueUtf8(mgr_, "openEnvProxy", values_.proxy);
    SetEditValueUtf8(mgr_, "openEnvBridgeProxy", values_.bridgeProxy);
    SetEditValueUtf8(mgr_, "openEnvForward", values_.forward);
    SetEditValueUtf8(mgr_, "openEnvBridge", values_.bridge);
    SetRichEditValueUtf8(mgr_, "openEnvArgs", values_.argsJson);
    SetRichEditValueUtf8(mgr_, "openEnvUrls", values_.urlsJson);
    SetRichEditValueUtf8(mgr_, "openEnvYunConfig", values_.yunConfigJson);
    SetRichEditValueUtf8(mgr_, "openEnvConfig", values_.configJson);
    SetRichEditValueUtf8(mgr_, "openEnvExtensions", values_.extensionsJson);
    SetRichEditValueUtf8(mgr_, "openEnvCookies", values_.cookiesJson);
    SetOptionSelected("openEnvExtensionsEnabled", values_.extensionsEnabled);
    SetOptionSelected("openEnvCookiesEnabled", values_.cookiesEnabled);
    SyncOptionalEditorState();

    SetReadOnly("openEnvDataCompact");
    SetReadOnly("openEnvEnvId");
    SetReadOnly("openEnvRemark");
    SetReadOnly("openEnvProxy");
    SetReadOnly("openEnvBridgeProxy");
    if (BuildRequestJson(nullptr)) {
      SetRichEditValueUtf8(mgr_, "openEnvRequestJson", values_.requestJson);
      lastCachedRequestJson_ = values_.cachedRequestJson;
    }

    BindButton("btnOpenEnvCancel", [this] { EndModal(wxID_CANCEL); });
    BindButton("btnOpenEnvApply", [this] {
      if (!ValidateAndCacheRequest(false)) {
        return;
      }
      SyncNormalizedFields();
      EndModal(wxID_OK);
    });
    BindButton("btnOpenEnvValidateJson", [this] {
      ValidateAndCacheRequest(true);
    });

    BindButton("openEnvExtensionsEnabled", [this] {
      MarkParametersEdited();
      SyncOptionalEditorState();
      RefreshRequestPreview();
    });
    BindButton("openEnvCookiesEnabled", [this] {
      MarkParametersEdited();
      SyncOptionalEditorState();
      RefreshRequestPreview();
    });
    BindValueChanged("openEnvForward");
    BindValueChanged("openEnvBridge");
    BindValueChanged("openEnvArgs");
    BindValueChanged("openEnvUrls");
    BindValueChanged("openEnvYunConfig");
    BindValueChanged("openEnvConfig");
    BindValueChanged("openEnvExtensions");
    BindValueChanged("openEnvCookies");

    SetClientSize(mgr_->GetPreferredSize(wxSize(920, 680)));
    SetMinSize(wxSize(760, 560));
    Layout();
    mgr_->SetSize(GetClientSize());
    mgr_->SendSizeEvent();
  }

  bool AppendJsonMember(rapidjson::Value &env,
                        rapidjson::Document::AllocatorType &allocator,
                        const char *name, std::string *json, JsonShape shape,
                        bool compact, std::string *errorMessage) {
    if (!json)
      return false;

    std::string raw = TrimUtf8(*json);
    if (raw.empty()) {
      raw = shape == JsonShape::Array ? "[]" : "{}";
    }
    if (raw.size() > kMaxRawJsonBytes) {
      if (errorMessage) {
        *errorMessage =
            Format("{} JSON 过大，请控制在 256KB 以内。", name).Utf8();
      }
      return false;
    }

    rapidjson::Document parsed;
    if (!ParseJsonDocument(raw, parsed, &raw)) {
      if (errorMessage) {
        *errorMessage = Format("{} JSON 解析失败，请检查格式。", name).Utf8();
      }
      return false;
    }
    if (shape == JsonShape::Array && !parsed.IsArray()) {
      if (errorMessage)
        *errorMessage = Format("{} 必须是 JSON 数组。", name).Utf8();
      return false;
    }
    if (shape == JsonShape::Object && !parsed.IsObject()) {
      if (errorMessage)
        *errorMessage = Format("{} 必须是 JSON 对象。", name).Utf8();
      return false;
    }

    if (std::string_view(name) == "args") {
      NormalizeJsonArrayStrings(parsed, parsed.GetAllocator(),
                                NormalizeCommandArgText);
    }

    rapidjson::Value copied;
    copied.CopyFrom(parsed, allocator);
    env.AddMember(rapidjson::Value(name, allocator), copied, allocator);
    *json = JsonToString(parsed, !compact);
    return true;
  }

  bool IsOptionSelected(const std::string &name, bool fallback) const {
    if (!mgr_)
      return fallback;
    if (auto *option = dynamic_cast<wxui::Option *>(mgr_->FindControl(name))) {
      return option->IsSelected();
    }
    return fallback;
  }

  void SetOptionSelected(const std::string &name, bool selected) {
    if (!mgr_)
      return;
    if (auto *option = dynamic_cast<wxui::Option *>(mgr_->FindControl(name))) {
      option->SetSelected(selected);
    }
  }

  void SetControlEnabled(const std::string &name, bool enabled) {
    if (!mgr_)
      return;
    if (auto *control = mgr_->FindControl(name)) {
      control->SetEnabled(enabled);
    }
  }

  void SyncOptionalEditorState() {
    values_.extensionsEnabled =
        IsOptionSelected("openEnvExtensionsEnabled", values_.extensionsEnabled);
    values_.cookiesEnabled =
        IsOptionSelected("openEnvCookiesEnabled", values_.cookiesEnabled);
    SetControlEnabled("openEnvExtensions", values_.extensionsEnabled);
    SetControlEnabled("openEnvCookies", values_.cookiesEnabled);
  }

  void RefreshRequestPreview() {
    if (syncingControls_)
      return;
    std::string errorMessage;
    if (BuildRequestJson(&errorMessage) &&
        ValidateBrowserOpenRequestStructure(values_.requestJson,
                                            &errorMessage)) {
      SetRichEditValueUtf8(mgr_, "openEnvRequestJson", values_.requestJson);
      CacheCurrentRequest(false);
      SetStatus(LocalizedCopy("请确认打开参数。", "請確認開啟參數。",
                              "Confirm open parameters."));
    } else {
      SetStatus(errorMessage);
    }
  }

  bool ValidateAndCacheRequest(bool normalizeFields) {
    std::string errorMessage;
    if (!BuildRequestJson(&errorMessage) ||
        !ValidateBrowserOpenRequestStructure(values_.requestJson,
                                             &errorMessage)) {
      SetStatus(errorMessage);
      return false;
    }
    if (normalizeFields) {
      SyncNormalizedFields();
    } else {
      SetRichEditValueUtf8(mgr_, "openEnvRequestJson", values_.requestJson);
    }
    if (!CacheCurrentRequest(true)) {
      return true;
    }
    SetStatus(LocalizedCopy("BrowserOpen JSON 校验通过，已缓存。",
                            "BrowserOpen JSON 驗證通過，已快取。",
                            "BrowserOpen JSON is valid and cached."));
    return true;
  }

  bool CacheCurrentRequest(bool surfaceError) {
    if (values_.requestJson.empty() ||
        JsonEquivalent(values_.requestJson, lastCachedRequestJson_)) {
      return true;
    }
    std::string errorMessage;
    bool changed = false;
    if (!SaveOpenEnvironmentRequestCache(values_.envId, values_.requestJson,
                                         &errorMessage, &changed)) {
      if (surfaceError) {
        SetStatus(errorMessage);
      }
      return false;
    }
    if (changed && parametersEdited_) {
      values_.requestCacheUpdated = true;
    }
    lastCachedRequestJson_ = values_.requestJson;
    return true;
  }

  bool BuildRequestJson(std::string *errorMessage) {
    values_.envId = GetEditValueUtf8(mgr_, "openEnvEnvId");
    values_.forward = GetEditValueUtf8(mgr_, "openEnvForward");
    values_.bridge = GetEditValueUtf8(mgr_, "openEnvBridge");
    values_.argsJson = GetRichEditValueUtf8(mgr_, "openEnvArgs");
    values_.urlsJson = GetRichEditValueUtf8(mgr_, "openEnvUrls");
    values_.yunConfigJson = GetRichEditValueUtf8(mgr_, "openEnvYunConfig");
    values_.configJson = GetRichEditValueUtf8(mgr_, "openEnvConfig");
    values_.extensionsJson = GetRichEditValueUtf8(mgr_, "openEnvExtensions");
    values_.cookiesJson = GetRichEditValueUtf8(mgr_, "openEnvCookies");
    values_.extensionsEnabled =
        IsOptionSelected("openEnvExtensionsEnabled", values_.extensionsEnabled);
    values_.cookiesEnabled =
        IsOptionSelected("openEnvCookiesEnabled", values_.cookiesEnabled);

    if (!IsSafeEnvId(values_.envId)) {
      if (errorMessage) {
        *errorMessage =
            LocalizedCopy("请输入有效的环境 ID。", "請輸入有效的環境 ID。",
                          "Enter a valid environment ID.");
      }
      return false;
    }

    rapidjson::Document doc(rapidjson::kObjectType);
    auto &allocator = doc.GetAllocator();
    rapidjson::Value env(rapidjson::kObjectType);
    AddStringMember(env, "envId", values_.envId, allocator);
    AddStringMember(env, "forward", values_.forward, allocator);
    if (!TrimUtf8(values_.bridge).empty()) {
      AddStringMember(env, "bridge", values_.bridge, allocator);
    }

    if (!AppendJsonMember(env, allocator, "args", &values_.argsJson,
                          JsonShape::Array, false, errorMessage)) {
      return false;
    }
    if (!AppendJsonMember(env, allocator, "urls", &values_.urlsJson,
                          JsonShape::Array, false, errorMessage)) {
      return false;
    }
    if (!AppendJsonMember(env, allocator, "yunConfig", &values_.yunConfigJson,
                          JsonShape::Object, false, errorMessage)) {
      return false;
    }
    if (!AppendJsonMember(env, allocator, "config", &values_.configJson,
                          JsonShape::Object, false, errorMessage)) {
      return false;
    }
    if (values_.extensionsEnabled) {
      if (!AppendJsonMember(env, allocator, "extensions",
                            &values_.extensionsJson, JsonShape::Array, false,
                            errorMessage)) {
        return false;
      }
    }
    if (values_.cookiesEnabled) {
      if (!AppendJsonMember(env, allocator, "cookies", &values_.cookiesJson,
                            JsonShape::Array, false, errorMessage)) {
        return false;
      }
    }

    rapidjson::Value envs(rapidjson::kArrayType);
    envs.PushBack(env, allocator);
    doc.AddMember("envs", envs, allocator);
    values_.requestJson = JsonToString(doc, true);
    return true;
  }

  void SyncNormalizedFields() {
    syncingControls_ = true;
    SetRichEditValueUtf8(mgr_, "openEnvArgs", values_.argsJson);
    SetRichEditValueUtf8(mgr_, "openEnvUrls", values_.urlsJson);
    SetRichEditValueUtf8(mgr_, "openEnvYunConfig", values_.yunConfigJson);
    SetRichEditValueUtf8(mgr_, "openEnvConfig", values_.configJson);
    SetRichEditValueUtf8(mgr_, "openEnvExtensions", values_.extensionsJson);
    SetRichEditValueUtf8(mgr_, "openEnvCookies", values_.cookiesJson);
    SetRichEditValueUtf8(mgr_, "openEnvRequestJson", values_.requestJson);
    syncingControls_ = false;
  }

  void SetText(const std::string &name, const std::string &text) {
    if (!mgr_)
      return;
    if (auto *control = mgr_->FindControl(name)) {
      control->SetText(text);
    }
  }

  void SetReadOnly(const std::string &name) {
    if (!mgr_)
      return;
    if (auto *edit = dynamic_cast<wxui::Edit *>(mgr_->FindControl(name))) {
      edit->SetReadOnly(true);
      return;
    }
    if (auto *edit = dynamic_cast<wxui::RichEdit *>(mgr_->FindControl(name))) {
      edit->SetReadOnly(true);
    }
  }

  void SetStatus(const std::string &text) {
    SetText("openEnvStatusText", text);
  }

  template <class Fn> void BindButton(const std::string &name, Fn fn) {
    if (!mgr_)
      return;
    if (auto *button = mgr_->FindControl(name)) {
      button->Bind("click",
                   [fn = std::move(fn)](const wxui::NotifyEvent &) { fn(); });
    }
  }

  void MarkParametersEdited() {
    if (!syncingControls_) {
      parametersEdited_ = true;
    }
  }

  void BindValueChanged(const std::string &name) {
    if (!mgr_)
      return;
    if (auto *control = mgr_->FindControl(name)) {
      control->Bind("valuechanged", [this](const wxui::NotifyEvent &) {
        MarkParametersEdited();
        RefreshRequestPreview();
      });
    }
  }

  OpenEnvironmentValues values_;
  std::string lastCachedRequestJson_;
  wxui::UIManager *mgr_ = nullptr;
  bool syncingControls_ = false;
  bool parametersEdited_ = false;
};

std::string JsonValueToTraceString(const rapidjson::Value &value) {
  if (value.IsString()) {
    return {value.GetString(), value.GetStringLength()};
  }
  if (value.IsInt64())
    return std::to_string(value.GetInt64());
  if (value.IsUint64())
    return std::to_string(value.GetUint64());
  if (value.IsInt())
    return std::to_string(value.GetInt());
  if (value.IsUint())
    return std::to_string(value.GetUint());
  if (value.IsDouble()) {
    std::ostringstream out;
    out << value.GetDouble();
    return out.str();
  }
  if (value.IsBool())
    return value.GetBool() ? "true" : "false";
  if (value.IsNull())
    return "null";
  return JsonToString(value, false);
}

bool TracePathLooksSensitive(const std::string &path) {
  const std::string lower = ToLowerAscii(path);
  return lower.find("password") != std::string::npos ||
         lower.find("passwd") != std::string::npos ||
         lower.find("secret") != std::string::npos ||
         lower.find("token") != std::string::npos ||
         lower.find("authorization") != std::string::npos ||
         lower.find("credential") != std::string::npos ||
         lower.find("cookie") != std::string::npos;
}

std::string DiagnosticTraceValue(const std::string &path,
                                 const rapidjson::Value &value) {
  if (TracePathLooksSensitive(path)) {
    return "[redacted]";
  }
  std::string text = JsonValueToTraceString(value);
  const std::string lowerPath = ToLowerAscii(path);
  if (value.IsString() && (lowerPath.find("proxy") != std::string::npos ||
                           text.find("://") != std::string::npos)) {
    text = RedactProxyUrl(text);
  }
  return text;
}

void AppendFlattenedJson(std::ostringstream &out, const rapidjson::Value &value,
                         const std::string &prefix, int depth, int *lines,
                         int maxLines) {
  if (!lines || *lines >= maxLines)
    return;
  if (depth > 6) {
    out << "  - " << prefix << ": " << JsonToString(value, false) << "\n";
    ++(*lines);
    return;
  }

  if (value.IsObject()) {
    if (value.MemberCount() == 0) {
      out << "  - " << prefix << ": {}\n";
      ++(*lines);
      return;
    }
    for (auto it = value.MemberBegin();
         it != value.MemberEnd() && *lines < maxLines; ++it) {
      const std::string name(it->name.GetString(), it->name.GetStringLength());
      AppendFlattenedJson(out, it->value,
                          prefix.empty() ? name : prefix + "." + name,
                          depth + 1, lines, maxLines);
    }
    return;
  }

  if (value.IsArray()) {
    if (value.Empty()) {
      out << "  - " << prefix << ": []\n";
      ++(*lines);
      return;
    }
    rapidjson::SizeType index = 0;
    for (const auto &item : value.GetArray()) {
      if (*lines >= maxLines)
        break;
      AppendFlattenedJson(
          out, item, Format("{}[{}]", StringFromUtf8(prefix), index).Utf8(),
          depth + 1, lines, maxLines);
      ++index;
    }
    return;
  }

  out << "  - " << prefix << ": " << DiagnosticTraceValue(prefix, value)
      << "\n";
  ++(*lines);
}

struct NetworkDiagnosticRequestView {
  bool parsed = false;
  std::string proxy;
  std::string bridgeProxy;
  std::string url;
};

NetworkDiagnosticRequestView
ParseNetworkDiagnosticRequestView(const std::string &request) {
  NetworkDiagnosticRequestView view;
  rapidjson::Document doc;
  if (request.empty() ||
      doc.Parse(request.data(), request.size()).HasParseError() ||
      !doc.IsObject()) {
    return view;
  }
  view.parsed = true;
  view.proxy = FindDisplayField(doc, {"proxy"});
  view.bridgeProxy = FindDisplayField(doc, {"bridgeProxy"});
  view.url = FindDisplayField(doc, {"url"});
  return view;
}

std::string BuildNetworkDiagnosticPlanTrace(const std::string &request) {
  const NetworkDiagnosticRequestView view =
      ParseNetworkDiagnosticRequestView(request);
  std::ostringstream out;
  out << "[00%] 等待开始检测\n";
  if (!view.parsed) {
    out << "  - 参数状态: 请求对象解析失败，请检查左侧控件。\n";
    return out.str();
  }
  out << "  - 目标 URL: " << (view.url.empty() ? "-" : view.url) << "\n";
  out << "  - 目标代理: " << ProxyEndpointSummary(view.proxy) << "\n";
  out << "  - 前置代理桥: " << ProxyEndpointSummary(view.bridgeProxy) << "\n";
  out << "  - 协议策略: 用户输入什么协议，NetworkDiagnostics "
         "就按什么协议检测。\n";
  out << "  - 输出策略: 不显示原始 JSON，不展开代理凭据。\n";
  out << "\n覆盖项\n";
  out << "  - 参数语法、URL scheme、代理 URL scheme 与长度边界\n";
  out << "  - SDK NetworkDiagnostics 调用入口与同步返回码\n";
  out << "  - 本地 bridge 启动、监听端口、运行状态与错误字段\n";
  out << "  - 上游代理链路、DNS/TCP/HTTP CONNECT/SOCKS5/认证诊断事件\n";
  out << "  - 目标 URL Probe、出口连通性、SDK 原始事件诊断归档\n";
  return out.str();
}

std::string BuildSystemProxyDiagnosticReport(const std::string &response,
                                             bool callOk, int code,
                                             const std::string &message,
                                             long long elapsedMs,
                                             bool *passedOut) {
  if (passedOut)
    *passedOut = false;
  std::ostringstream out;
  out << "[00%] 开始检测当前系统代理\n";
  out << "  - SDK 调用: " << (callOk ? "已返回" : "调用失败") << "\n";
  out << "  - SDK code: " << code << "\n";
  out << "  - SDK message: "
      << (TrimUtf8(message).empty() ? "-" : TrimUtf8(message)) << "\n";
  out << "  - elapsed: " << elapsedMs << " ms\n";

  if (response.empty()) {
    out << "\n结论\n";
    out << "[ERROR] 系统代理检测失败：SDK 未返回诊断体。\n";
    return out.str();
  }

  rapidjson::Document doc;
  if (!ParseJsonDocument(response, doc) || !doc.IsObject()) {
    out << "\n结论\n";
    out << "[ERROR] 系统代理检测失败：诊断体不是合法 JSON。\n";
    out << "  - response bytes: " << response.size() << "\n";
    return out.str();
  }

  const std::string status = FindDisplayField(doc, {"status"});
  const std::string route = FindDisplayField(doc, {"route"});
  const std::string connectionType = FindDisplayField(doc, {"connectionType"});
  bool bridgeSupported = false;
  if (const auto *value = FindMember(doc, {"bridgeSupported"})) {
    if (value->IsBool()) {
      bridgeSupported = value->GetBool();
    } else if (value->IsInt()) {
      bridgeSupported = value->GetInt() != 0;
    } else if (value->IsUint()) {
      bridgeSupported = value->GetUint() != 0;
    } else if (value->IsString()) {
      const std::string lower =
          ToLowerAscii(TrimUtf8({value->GetString(), value->GetStringLength()}));
      bridgeSupported = lower == "true" || lower == "1" || lower == "ok";
    }
  }

  const rapidjson::Value *proxy = FindMember(doc, {"systemProxy"});
  std::string type;
  std::string host;
  std::string port;
  std::string pacUrl;
  std::string autoDetect;
  std::string bypassCount;
  if (proxy && proxy->IsObject()) {
    type = FindDisplayField(*proxy, {"type"});
    host = FindDisplayField(*proxy, {"host"});
    port = FindDisplayField(*proxy, {"port"});
    pacUrl = FindDisplayField(*proxy, {"pacUrl"});
    autoDetect = FindDisplayField(*proxy, {"autoDetect"});
    bypassCount = FindDisplayField(*proxy, {"bypassCount"});
  }

  const bool supported = callOk && code == 0 && bridgeSupported;
  if (passedOut)
    *passedOut = supported;

  out << "\n系统代理快照\n";
  out << "  - status: " << (status.empty() ? "-" : status) << "\n";
  out << "  - type: " << (type.empty() ? "-" : type) << "\n";
  out << "  - endpoint: "
      << (host.empty() ? "-" : host + (port.empty() ? "" : ":" + port))
      << "\n";
  out << "  - pacUrl: " << (pacUrl.empty() ? "-" : pacUrl) << "\n";
  out << "  - autoDetect: " << (autoDetect.empty() ? "-" : autoDetect)
      << "\n";
  out << "  - bypassCount: " << (bypassCount.empty() ? "0" : bypassCount)
      << "\n";
  out << "  - connectionType: "
      << (connectionType.empty() ? "-" : connectionType) << "\n";
  out << "  - bridgeSupported: " << (bridgeSupported ? "true" : "false")
      << "\n";
  out << "  - bridge upstream route: "
      << (route.empty() ? "-" : RedactProxyUrl(route)) << "\n";

  out << "\n结论\n";
  if (supported) {
    out << "[OK] 当前系统代理可以转换为 libuvbrg upstream。\n";
  } else if (status == "none") {
    if (connectionType == "VPN" || connectionType == "TUN") {
      out << "[WARN] 当前系统未配置 HTTP/SOCKS 代理；bridge fallback "
             "不会设置 upstream，最终出口由系统 VPN/TUN 路由决定。\n";
    } else {
      out << "[WARN] 当前系统未配置代理；bridge fallback 会走直连。\n";
    }
  } else if (status == "unsupported_pac") {
    out << "[WARN] 当前系统代理是 PAC，SDK 目前只能识别，尚不能转换成 "
           "libuvbrg upstream。\n";
  } else if (status == "unsupported_auto_detect") {
    out << "[WARN] 当前系统代理是自动发现，SDK 目前只能识别，尚不能转换成 "
           "libuvbrg upstream。\n";
  } else if (status == "unsupported_socks4") {
    out << "[WARN] 当前系统代理是 SOCKS4，libuvbrg fallback 目前不使用它。\n";
  } else {
    out << "[ERROR] 系统代理存在，但没有得到 bridge 可用 route。\n";
  }

  out << "\n原始字段\n";
  int lines = 0;
  AppendFlattenedJson(out, doc, "", 0, &lines, 40);
  out << "\n[100%] 系统代理检测完成。\n";
  return out.str();
}

bool JsonValueToBool(const rapidjson::Value &value, bool *out) {
  if (!out)
    return false;
  if (value.IsBool()) {
    *out = value.GetBool();
    return true;
  }
  if (value.IsInt()) {
    *out = value.GetInt() != 0;
    return true;
  }
  if (value.IsUint()) {
    *out = value.GetUint() != 0;
    return true;
  }
  if (value.IsString()) {
    const std::string lower =
        ToLowerAscii(TrimUtf8({value.GetString(), value.GetStringLength()}));
    if (lower == "true" || lower == "1" || lower == "ok" ||
        lower == "success") {
      *out = true;
      return true;
    }
    if (lower == "false" || lower == "0" || lower == "failed" ||
        lower == "fail" || lower == "error") {
      *out = false;
      return true;
    }
  }
  return false;
}

bool FindBoolField(const rapidjson::Value &object,
                   std::initializer_list<const char *> names, bool *out) {
  if (const auto *value = FindMember(object, names)) {
    return JsonValueToBool(*value, out);
  }
  return false;
}

bool FindIntField(const rapidjson::Value &object,
                  std::initializer_list<const char *> names, int *out) {
  if (!out)
    return false;
  if (const auto *value = FindMember(object, names)) {
    if (value->IsInt() || value->IsUint() || value->IsInt64() ||
        value->IsUint64()) {
      *out = JsonValueToInt(*value, 0);
      return true;
    }
    if (value->IsString()) {
      try {
        *out =
            std::stoi(TrimUtf8({value->GetString(), value->GetStringLength()}));
        return true;
      } catch (...) {
        return false;
      }
    }
  }
  return false;
}

void AddUniqueDiagnosticLine(std::vector<std::string> *lines, std::string line,
                             std::size_t limit = 16) {
  if (!lines)
    return;
  line = TrimUtf8(std::move(line));
  if (line.empty())
    return;
  for (const auto &existing : *lines) {
    if (existing == line)
      return;
  }
  if (lines->size() < limit)
    lines->push_back(std::move(line));
}

bool DiagnosticKeyLooksLikeFailure(const std::string &lowerKey) {
  return lowerKey.find("error") != std::string::npos ||
         lowerKey.find("fail") != std::string::npos ||
         lowerKey.find("timeout") != std::string::npos ||
         lowerKey.find("reject") != std::string::npos ||
         lowerKey.find("refuse") != std::string::npos ||
         lowerKey.find("denied") != std::string::npos ||
         lowerKey.find("unreachable") != std::string::npos;
}

bool DiagnosticTextLooksLikeFailure(const std::string &text) {
  const std::string lower = ToLowerAscii(text);
  if (lower.empty() || lower == "ok" || lower == "success" || lower == "none" ||
      lower == "null" || lower == "no error" || lower == "no errors") {
    return false;
  }
  return lower.find("failed") != std::string::npos ||
         lower.find("failure") != std::string::npos ||
         lower.find("error") != std::string::npos ||
         lower.find("timeout") != std::string::npos ||
         lower.find("rejected") != std::string::npos ||
         lower.find("refused") != std::string::npos ||
         lower.find("denied") != std::string::npos ||
         lower.find("unreachable") != std::string::npos ||
         text.find("失败") != std::string::npos ||
         text.find("错误") != std::string::npos ||
         text.find("超时") != std::string::npos ||
         text.find("拒绝") != std::string::npos;
}

std::string CompactDiagnosticMessage(std::string message) {
  message = TrimUtf8(std::move(message));
  if (message.empty())
    return "-";
  const auto newline = message.find_first_of("\r\n");
  if (newline != std::string::npos) {
    message = TrimUtf8(message.substr(0, newline));
    if (message.empty())
      message = "SDK 返回了错误诊断体";
    message += "（诊断体已在右侧解析，不展开原文）";
  }
  constexpr std::size_t kMaxMessageBytes = 240;
  if (message.size() > kMaxMessageBytes) {
    message.resize(kMaxMessageBytes);
    message += "...";
  }
  return message;
}

bool DiagnosticKeyLooksLikePositiveBool(const std::string &lowerKey) {
  return lowerKey == "ok" || lowerKey == "success" || lowerKey == "succeeded" ||
         lowerKey == "reachable" || lowerKey == "connected" ||
         lowerKey == "resolved" || lowerKey == "started" ||
         lowerKey == "running" || lowerKey == "runningafterstart" ||
         lowerKey == "authenticated" || lowerKey == "verified";
}

void CollectDiagnosticSignalHints(const rapidjson::Value &value,
                                  const std::string &path,
                                  std::vector<std::string> *errors,
                                  std::vector<std::string> *warnings,
                                  int depth) {
  if (depth > 5)
    return;

  if (value.IsObject()) {
    for (auto it = value.MemberBegin(); it != value.MemberEnd(); ++it) {
      const std::string name(it->name.GetString(), it->name.GetStringLength());
      const std::string childPath = path.empty() ? name : path + "." + name;
      const std::string lowerName = ToLowerAscii(name);
      const rapidjson::Value &child = it->value;

      if (child.IsString()) {
        const std::string text =
            TrimUtf8({child.GetString(), child.GetStringLength()});
        if (!text.empty() && (DiagnosticKeyLooksLikeFailure(lowerName) ||
                              DiagnosticTextLooksLikeFailure(text))) {
          AddUniqueDiagnosticLine(errors,
                                  childPath + ": " +
                                      DiagnosticTraceValue(childPath, child));
        }
      } else if (child.IsBool()) {
        if (child.GetBool() && DiagnosticKeyLooksLikeFailure(lowerName)) {
          AddUniqueDiagnosticLine(errors, childPath + " = true");
        } else if (!child.GetBool() &&
                   DiagnosticKeyLooksLikePositiveBool(lowerName)) {
          AddUniqueDiagnosticLine(errors, childPath + " = false");
        }
      }

      CollectDiagnosticSignalHints(child, childPath, errors, warnings,
                                   depth + 1);
    }
    return;
  }

  if (value.IsArray()) {
    rapidjson::SizeType index = 0;
    for (const auto &item : value.GetArray()) {
      if (index >= 12) {
        AddUniqueDiagnosticLine(warnings, path + ": 明细过长，仅分析前 12 项。",
                                8);
        break;
      }
      CollectDiagnosticSignalHints(
          item, Format("{}[{}]", StringFromUtf8(path), index).Utf8(), errors,
          warnings, depth + 1);
      ++index;
    }
  }
}

void AppendNetworkDiagnosticEventSummary(std::ostringstream &out,
                                         const rapidjson::Value *events) {
  out << "\nSDK 事件时间线\n";
  if (!events || !events->IsArray()) {
    out << "  - 未上报 events 数组。\n";
    return;
  }
  if (events->Empty()) {
    out << "  - events: []\n";
    return;
  }

  rapidjson::SizeType index = 0;
  for (const auto &event : events->GetArray()) {
    if (index >= 12) {
      out << "  - ... 事件较多，已截断到前 12 项。\n";
      break;
    }
    out << "  - [" << index << "] ";
    if (!event.IsObject()) {
      out << DiagnosticTraceValue("events", event) << "\n";
      ++index;
      continue;
    }

    const std::string name =
        FindDisplayField(event, {"type", "event", "eventName", "name"});
    const std::string eventId =
        FindDisplayField(event, {"eventId", "id", "code"});
    const std::string msg =
        FindDisplayField(event, {"msg", "message", "error"});
    out << (name.empty() ? "event" : name);
    if (!eventId.empty())
      out << " | id=" << eventId;
    if (!msg.empty()) {
      const std::string key =
          DiagnosticTextLooksLikeFailure(msg) ? " | [ERROR] " : " | msg=";
      out << key << msg;
    }
    out << "\n";

    if (const auto *diagnostics = FindMember(event, {"diagnostics"})) {
      const std::string error =
          diagnostics->IsObject()
              ? FindDisplayField(*diagnostics,
                                 {"error", "err", "message", "msg", "reason"})
              : DiagnosticTraceValue("diagnostics", *diagnostics);
      if (!TrimUtf8(error).empty() && error != "{}" && error != "[]") {
        out << (DiagnosticTextLooksLikeFailure(error) ? "    [ERROR] "
                                                      : "    - ")
            << "diagnostics: " << error << "\n";
      }
    }
    ++index;
  }
}

struct NetworkDiagnosticReport {
  std::string text;
  std::string status;
  bool passed = false;
  int progress = 88;
};

NetworkDiagnosticReport BuildNetworkDiagnosticResponseReport(
    std::string trace, const std::string &response, bool callOk, int code,
    const std::string &message, long long elapsedMs) {
  NetworkDiagnosticReport report;
  report.progress = 78;
  report.status = "NetworkDiagnostics 未返回可确认的诊断结果。";

  std::vector<std::string> errors;
  std::vector<std::string> warnings;
  const std::string messageSummary = CompactDiagnosticMessage(message);
  if (!callOk) {
    AddUniqueDiagnosticLine(&errors, "SDK 调用未成功，未进入完整代理探测。");
  }
  if (code != 0) {
    AddUniqueDiagnosticLine(&warnings,
                            "SDK 同步返回码非 0: " + std::to_string(code), 8);
  }
  if (messageSummary != "-" && DiagnosticTextLooksLikeFailure(messageSummary)) {
    AddUniqueDiagnosticLine(&errors, "SDK message: " + messageSummary);
  }

  std::ostringstream out;
  out << trace;
  out << "\n[82%] SDK 返回，开始判断代理链路是否真正可用\n";
  out << "  - SDK call ok: " << (callOk ? "true" : "false") << "\n";
  out << "  - SDK code: " << code << "\n";
  out << "  - SDK message: " << messageSummary << "\n";
  out << "  - elapsed: " << elapsedMs << " ms\n";

  if (response.empty()) {
    AddUniqueDiagnosticLine(&errors, "SDK 响应体为空，无法确认代理是否连通。");
    out << "\n结论\n";
    out << "[ERROR] 代理检测未通过：没有收到 SDK 诊断体。\n";
    out << "\n建议\n";
    out << "  - 确认 BroSDK 已初始化，并检查本地服务 / 动态库调用是否正常。\n";
    out << "\n[76%] 诊断未通过，未标记为 100%。\n";
    report.text = out.str();
    report.status = "NetworkDiagnostics 未收到诊断体。";
    report.progress = 76;
    return report;
  }

  rapidjson::Document doc;
  if (doc.Parse(response.data(), response.size()).HasParseError() ||
      !doc.IsObject()) {
    AddUniqueDiagnosticLine(&errors,
                            "SDK 响应不是合法 JSON，无法解析链路结果。");
    out << "\n结论\n";
    out << "[ERROR] 代理检测未通过：诊断体解析失败。\n";
    out << "  - response bytes: " << response.size() << "\n";
    out << "\n建议\n";
    out << "  - 请检查 SDK 版本与 brostu 使用的接口契约是否一致。\n";
    out << "\n[78%] 诊断未通过，未标记为 100%。\n";
    report.text = out.str();
    report.status = "NetworkDiagnostics 诊断体解析失败。";
    report.progress = 78;
    return report;
  }

  bool topOk = false;
  const bool hasTopOk = FindBoolField(doc, {"ok"}, &topOk);
  int topCode = 0;
  const bool hasTopCode = FindIntField(doc, {"code"}, &topCode);
  const std::string topMsg = FindDisplayField(doc, {"msg", "message"});

  if (!hasTopOk) {
    AddUniqueDiagnosticLine(&errors,
                            "SDK 顶层未上报 ok=true，不能确认代理连通。");
  } else if (!topOk) {
    AddUniqueDiagnosticLine(&errors,
                            "SDK 顶层 ok=false，代理或目标 URL 探测失败。");
  }
  if (hasTopCode && topCode != 0) {
    AddUniqueDiagnosticLine(&errors,
                            "SDK 顶层 code=" + std::to_string(topCode));
  }
  if (!topMsg.empty() && DiagnosticTextLooksLikeFailure(topMsg)) {
    AddUniqueDiagnosticLine(&errors, "SDK 顶层 msg: " + topMsg);
  }

  const rapidjson::Value *data = FindMember(doc, {"data"});
  if (!data || !data->IsObject()) {
    AddUniqueDiagnosticLine(&errors,
                            "SDK 未上报 data 对象，缺少 Bridge/Probe 明细。");
  } else {
    bool started = false;
    if (FindBoolField(*data, {"started"}, &started) && !started) {
      AddUniqueDiagnosticLine(&errors, "本地 bridge 未启动。");
    }
    bool runningAfterStart = false;
    if (FindBoolField(*data, {"runningAfterStart"}, &runningAfterStart) &&
        !runningAfterStart) {
      AddUniqueDiagnosticLine(&errors, "本地 bridge 启动后没有保持运行。");
    }
    const std::string dataError = FindDisplayField(*data, {"error"});
    if (!TrimUtf8(dataError).empty() && dataError != "null") {
      AddUniqueDiagnosticLine(&errors, "data.error: " + dataError);
    }
    CollectDiagnosticSignalHints(*data, "data", &errors, &warnings, 0);
  }

  report.passed = callOk && hasTopOk && topOk &&
                  (!hasTopCode || topCode == 0) && errors.empty();
  report.progress = report.passed ? 100 : 88;
  report.status = report.passed ? "代理链路检测通过，目标 URL Probe 已完成。"
                                : "代理链路未通过，错误位置已用红色标出。";

  out << "\n结论\n";
  if (report.passed) {
    out << "[OK] 代理链路检测通过：SDK 返回 ok=true，未发现错误字段。\n";
  } else {
    out << "[ERROR] 代理链路检测未通过，进度停留在 " << report.progress
        << "%。\n";
    for (const auto &error : errors) {
      out << "[ERROR] " << error << "\n";
    }
  }
  for (const auto &warning : warnings) {
    out << "[WARN] " << warning << "\n";
  }

  out << "\n执行链路摘要\n";
  out << "  1. 参数校验: 已通过左侧控件校验，显示层已脱敏代理凭据。\n";
  out << "  2. SDK 调用: " << (callOk ? "已返回" : "调用失败") << "，耗时 "
      << elapsedMs << " ms。\n";
  out << "  3. 顶层结果: ok="
      << (hasTopOk ? (topOk ? "true" : "false") : "未上报")
      << ", code=" << (hasTopCode ? std::to_string(topCode) : "未上报")
      << ", msg=" << (topMsg.empty() ? "-" : topMsg) << "\n";
  out << "  4. 通过条件: SDK call ok=true，顶层 ok=true，code=0，且 data / "
         "urlProbe / events 中未发现错误信号。\n";

  if (data && data->IsObject()) {
    out << "\nBridge 与 Probe 快照\n";
    for (const char *name :
         {"started", "runningAfterStart", "listenPort", "error"}) {
      const auto *value = FindMember(*data, {name});
      out << "  - " << name << ": "
          << (value ? DiagnosticTraceValue(name, *value) : "未上报") << "\n";
    }

    if (const auto *chain = FindMember(*data, {"chain"})) {
      out << "\n代理链路\n";
      out << "  - targetProxy: "
          << FindDisplayField(*chain, {"targetProxy", "proxy"}) << "\n";
      out << "  - jumpCount: "
          << FindDisplayField(*chain, {"jumpCount", "jumps"}) << "\n";
    }

    if (const auto *urlProbe = FindMember(*data, {"urlProbe"})) {
      out << "\nURL Probe 摘要\n";
      int lines = 0;
      AppendFlattenedJson(out, *urlProbe, "urlProbe", 0, &lines, 24);
      if (lines >= 24) {
        out << "  - ... Probe 明细较长，已截断到前 24 行。\n";
      }
    }

    AppendNetworkDiagnosticEventSummary(out, FindMember(*data, {"events"}));
  }

  out << "\n建议\n";
  if (report.passed) {
    out << "  - "
           "可以将当前参数作为可用代理参数复用；敏感凭据仍不会在日志中展开。\n";
  } else {
    out << "  - 优先查看上方红色 [ERROR] 行，它们就是本次停止前的失败点。\n";
    out << "  - 若是认证失败，请检查代理用户名、密码和代理协议是否匹配。\n";
    out << "  - 若是 TCP/DNS/CONNECT "
           "失败，请先确认代理地址端口可达，再检查前置代理桥配置。\n";
    out << "  - 若只有 URL Probe 失败，请换一个 https:// 目标 URL "
           "复测，以区分代理不可达和目标站点不可达。\n";
  }

  out << "\n"
      << (report.passed ? "[100%] 诊断通过。\n"
                        : "[88%] 诊断未通过，未标记为 100%。\n");
  report.text = out.str();
  return report;
}

bool LooksLikeEnvironmentArray(const rapidjson::Value &array) {
  if (!array.IsArray())
    return false;
  if (array.Empty())
    return true;
  for (const auto &item : array.GetArray()) {
    if (!item.IsObject())
      continue;
    if (FindMember(item, {"envId", "envID", "environmentId", "id"})) {
      return true;
    }
  }
  return false;
}

const rapidjson::Value *FindEnvironmentArray(const rapidjson::Value &value,
                                             int depth = 0) {
  if (depth > 4)
    return nullptr;
  if (value.IsArray()) {
    return LooksLikeEnvironmentArray(value) ? &value : nullptr;
  }
  if (!value.IsObject())
    return nullptr;

  for (const char *name : {"records", "list", "items", "rows", "envs"}) {
    const auto it = value.FindMember(name);
    if (it != value.MemberEnd() && it->value.IsArray()) {
      return &it->value;
    }
  }

  for (const char *name : {"data", "result", "payload"}) {
    const auto it = value.FindMember(name);
    if (it != value.MemberEnd()) {
      if (const auto *array = FindEnvironmentArray(it->value, depth + 1)) {
        return array;
      }
    }
  }

  for (auto it = value.MemberBegin(); it != value.MemberEnd(); ++it) {
    if (const auto *array = FindEnvironmentArray(it->value, depth + 1)) {
      return array;
    }
  }
  return nullptr;
}

const rapidjson::Value *
FindDirectEnvironmentArray(const rapidjson::Value &value) {
  if (!value.IsObject())
    return nullptr;
  for (const char *name : {"list", "records", "items", "rows", "envs"}) {
    const auto it = value.FindMember(name);
    if (it != value.MemberEnd() && it->value.IsArray()) {
      return &it->value;
    }
  }
  return nullptr;
}

bool HasPaginationMetadata(const rapidjson::Value &value) {
  if (!value.IsObject())
    return false;
  return FindMember(value, {"total", "totalCount", "count"}) ||
         FindMember(value, {"pageSize", "size"}) ||
         FindMember(value, {"currentPage", "pageIndex", "pageNo", "page"});
}

bool IsEmptyPagePayload(const rapidjson::Value &value) {
  if (value.IsNull())
    return true;
  if (value.IsArray())
    return value.Empty();
  return value.IsObject() && value.MemberCount() == 0;
}

bool HasEmptyPagePayload(const rapidjson::Value &value) {
  if (!value.IsObject())
    return false;
  for (const char *name : {"data", "result", "payload"}) {
    const auto it = value.FindMember(name);
    if (it != value.MemberEnd() && IsEmptyPagePayload(it->value))
      return true;
  }
  return false;
}

const rapidjson::Value *FindPaginationObject(const rapidjson::Value &value) {
  if (!value.IsObject())
    return nullptr;

  for (const char *name : {"data", "result", "payload"}) {
    const auto it = value.FindMember(name);
    if (it != value.MemberEnd() && it->value.IsObject() &&
        (FindDirectEnvironmentArray(it->value) ||
         HasPaginationMetadata(it->value))) {
      return &it->value;
    }
  }

  if (FindDirectEnvironmentArray(value) || HasPaginationMetadata(value))
    return &value;
  return nullptr;
}

EnvironmentRow BuildEnvironmentRow(const rapidjson::Value &value) {
  EnvironmentRow row;
  row.rawJson = JsonToString(value, true);
  if (!value.IsObject()) {
    row.envId = JsonValueToDisplayString(value);
    return row;
  }

  row.envId =
      FindDisplayField(value, {"envId", "envID", "environmentId", "id"});
  row.name = FindDisplayField(
      value, {"envName", "name", "environmentName", "title", "profileName"});
  row.status = FindDisplayField(value,
                                {"status", "statusName", "statusText", "state",
                                 "stateName", "runningStatus", "runningState",
                                 "browserStatus", "browserState",
                                 "openStatus", "runStatus"});
  row.kernel =
      FindDisplayField(value, {"kernel", "browserKernel", "kernelType",
                               "browserType", "core", "coreType"});
  row.kernelVersion =
      FindDisplayField(value, {"kernelVersion", "browserVersion", "brwVersion",
                               "coreVersion", "uaVersion", "version"});
  if (const auto *finger = FindMember(value, {"finger", "fingerprint"})) {
    if (row.kernel.empty()) {
      row.kernel = FindDisplayField(*finger, {"kernel"});
    }
    if (row.kernelVersion.empty()) {
      row.kernelVersion =
          FindDisplayField(*finger, {"kernelVersion", "uaVersion", "version"});
    }
  }
  row.topic = FindDisplayField(value, {"topic", "profileTopic"});
  row.proxy = FindDisplayField(
      value, {"proxy", "proxyUrl", "proxyHost", "proxyIp", "ip", "ipAddress"});
  if (!row.proxy.empty()) {
    row.proxy = RedactProxyUrl(row.proxy);
  }
  row.bridgeProxy = FindDisplayField(
      value, {"bridgeProxy", "bridge_proxy", "jumpProxy", "jump_proxy",
              "jumperProxy", "tunnelProxy"});
  if (!row.bridgeProxy.empty()) {
    row.bridgeProxy = RedactProxyUrl(row.bridgeProxy);
  }
  row.customer = FindDisplayField(value, {"customerId", "groupId", "groupName",
                                          "owner", "account", "remark"});
  row.serial = FindDisplayField(value, {"serial", "serialNo", "seq", "index"});
  row.createdAt = FindDisplayField(
      value, {"createdAt", "created_at", "createAt", "create_at",
              "createTime", "create_time", "createdTime", "creationTime",
              "createDate"});
  row.updatedAt = FindDisplayField(
      value, {"updatedAt", "updated_at", "updateAt", "update_at",
              "updateTime", "update_time", "modifiedAt", "modified_at",
              "modifiedTime", "modifyTime", "lastUpdateTime",
              "lastUpdatedAt", "lastModifiedAt", "createdAt", "createTime"});
  return row;
}

AppDatabase::EnvironmentRecord
MakeEnvironmentRecord(const EnvironmentRow &row, const std::string &source) {
  AppDatabase::EnvironmentRecord record;
  record.envId = row.envId;
  record.name = row.name;
  record.status = row.status;
  record.kernel = row.kernelVersion.empty()
                      ? row.kernel
                      : (row.kernel.empty() ? row.kernelVersion
                                            : row.kernel + " " +
                                                  row.kernelVersion);
  record.proxy = row.proxy;
  record.customer = row.customer;
  record.createdAt = row.createdAt;
  record.updatedAt = row.updatedAt;
  record.dataJson = row.rawJson;
  record.source = source;
  return record;
}

void PersistEnvironmentRows(const std::vector<EnvironmentRow> &rows,
                            const std::string &source) {
  for (const auto &row : rows) {
    AppDatabase::Get().UpsertEnvironment(MakeEnvironmentRecord(row, source));
  }
}

bool IsEnvironmentPinVolatileJsonKey(const std::string &key) {
  std::string lower = ToLowerAscii(TrimUtf8(key));
  lower.erase(std::remove_if(lower.begin(), lower.end(),
                             [](unsigned char ch) {
                               return ch == '_' || ch == '-' || ch == ' ';
                             }),
              lower.end());
  return lower == "status" || lower == "statusname" ||
         lower == "statustext" || lower == "state" ||
         lower == "statename" || lower == "runningstatus" ||
         lower == "runningstate" || lower == "browserstatus" ||
         lower == "browserstate" || lower == "openstatus" ||
         lower == "runstatus" || lower == "progress" ||
         lower == "percent" || lower == "pid" || lower == "processid" ||
         lower == "debuggingport" || lower == "remotedebuggingport" ||
         lower == "debugport" || lower == "websocketdebuggerurl" ||
         lower == "wsendpoint" || lower == "updatedat" ||
         lower == "updateat" || lower == "updatetime" ||
         lower == "modifiedat" || lower == "modifytime" ||
         lower == "lastupdatetime" || lower == "lastupdatedat" ||
         lower == "lastmodifiedat" || lower == "lastseenat" ||
         lower == "lastoperatedat" || lower == "openedat" ||
         lower == "closedat" || lower == "starttime" ||
         lower == "stoptime";
}

void CopyStableEnvironmentJsonValue(
    const rapidjson::Value &source, rapidjson::Value &target,
    rapidjson::Document::AllocatorType &allocator) {
  if (source.IsObject()) {
    target.SetObject();
    std::vector<std::pair<std::string, const rapidjson::Value *>> members;
    members.reserve(source.MemberCount());
    for (auto it = source.MemberBegin(); it != source.MemberEnd(); ++it) {
      const std::string name(it->name.GetString(),
                             it->name.GetStringLength());
      if (IsEnvironmentPinVolatileJsonKey(name)) {
        continue;
      }
      members.emplace_back(name, &it->value);
    }
    std::sort(members.begin(), members.end(),
              [](const auto &lhs, const auto &rhs) {
                return lhs.first < rhs.first;
              });
    for (const auto &[name, value] : members) {
      rapidjson::Value copiedName;
      copiedName.SetString(name.c_str(),
                           static_cast<rapidjson::SizeType>(name.size()),
                           allocator);
      rapidjson::Value copiedValue;
      CopyStableEnvironmentJsonValue(*value, copiedValue, allocator);
      target.AddMember(copiedName, copiedValue, allocator);
    }
    return;
  }
  if (source.IsArray()) {
    target.SetArray();
    for (const auto &item : source.GetArray()) {
      rapidjson::Value copiedItem;
      CopyStableEnvironmentJsonValue(item, copiedItem, allocator);
      target.PushBack(copiedItem, allocator);
    }
    return;
  }
  target.CopyFrom(source, allocator);
}

std::string StableEnvironmentJsonForPin(const std::string &json) {
  rapidjson::Document source;
  if (!ParseJsonDocument(json, source)) {
    return TrimUtf8(json);
  }
  rapidjson::Document stable;
  CopyStableEnvironmentJsonValue(source, stable, stable.GetAllocator());
  return JsonToString(stable, false);
}

EnvironmentRow
EnvironmentRowFromRecord(const AppDatabase::EnvironmentRecord &record) {
  EnvironmentRow row;
  row.envId = record.envId;
  row.name = record.name;
  row.status = record.status;
  row.kernel = record.kernel;
  row.proxy = record.proxy;
  row.customer = record.customer;
  row.createdAt = record.createdAt;
  row.updatedAt = record.updatedAt;
  row.rawJson = record.dataJson;

  rapidjson::Document doc;
  if (!row.rawJson.empty() && ParseJsonDocument(row.rawJson, doc) &&
      doc.IsObject()) {
    const EnvironmentRow parsed = BuildEnvironmentRow(doc);
    if (row.name.empty())
      row.name = parsed.name;
    if (row.status.empty())
      row.status = parsed.status;
    if (!parsed.kernel.empty())
      row.kernel = parsed.kernel;
    if (!parsed.kernelVersion.empty())
      row.kernelVersion = parsed.kernelVersion;
    if (!parsed.topic.empty())
      row.topic = parsed.topic;
    if (!parsed.proxy.empty())
      row.proxy = parsed.proxy;
    if (!parsed.bridgeProxy.empty())
      row.bridgeProxy = parsed.bridgeProxy;
    if (!parsed.customer.empty())
      row.customer = parsed.customer;
    if (!parsed.serial.empty())
      row.serial = parsed.serial;
    if (!parsed.createdAt.empty())
      row.createdAt = parsed.createdAt;
    if (!parsed.updatedAt.empty())
      row.updatedAt = parsed.updatedAt;
  }

  if (row.kernelVersion.empty()) {
    const auto space = row.kernel.find(' ');
    if (space != std::string::npos) {
      row.kernelVersion = TrimUtf8(row.kernel.substr(space + 1));
      row.kernel = TrimUtf8(row.kernel.substr(0, space));
    }
  }
  return row;
}

bool EnvironmentRowsDifferForPin(
    const AppDatabase::EnvironmentRecord &local,
    const EnvironmentRow &remote) {
  if (!local.dataJson.empty() || !remote.rawJson.empty()) {
    return StableEnvironmentJsonForPin(local.dataJson) !=
           StableEnvironmentJsonForPin(remote.rawJson);
  }

  const EnvironmentRow localRow = EnvironmentRowFromRecord(local);
  const std::pair<std::string, std::string> fields[] = {
      {localRow.name, remote.name},
      {localRow.kernel, remote.kernel},
      {localRow.kernelVersion, remote.kernelVersion},
      {localRow.topic, remote.topic},
      {localRow.proxy, remote.proxy},
      {localRow.bridgeProxy, remote.bridgeProxy},
      {localRow.customer, remote.customer},
      {localRow.serial, remote.serial},
      {localRow.createdAt, remote.createdAt},
      {localRow.updatedAt, remote.updatedAt},
  };
  for (const auto &[lhs, rhs] : fields) {
    if (!rhs.empty() && TrimUtf8(lhs) != TrimUtf8(rhs)) {
      return true;
    }
  }
  return false;
}

std::size_t MarkChangedEnvironmentRowsFromBackend(
    const std::vector<EnvironmentRow> &rows) {
  std::vector<std::string> changedEnvIds;
  std::unordered_set<std::string> seen;
  for (const auto &row : rows) {
    const std::string envId = TrimUtf8(row.envId);
    if (envId.empty() || !seen.insert(envId).second) {
      continue;
    }

    std::string dbError;
    const auto cached = AppDatabase::Get().GetEnvironment(envId, &dbError);
    if (!dbError.empty()) {
      continue;
    }
    if (!cached || EnvironmentRowsDifferForPin(*cached, row)) {
      changedEnvIds.push_back(envId);
    }
  }

  for (auto it = changedEnvIds.rbegin(); it != changedEnvIds.rend(); ++it) {
    AppDatabase::Get().TouchEnvironmentOperation(*it);
  }
  return changedEnvIds.size();
}

void PrependRecentOperatedRows(std::vector<EnvironmentRow> &rows, int limit,
                               bool trimToLimit) {
  const auto records = AppDatabase::Get().GetRecentOperatedEnvironments(limit);
  if (records.empty())
    return;

  std::vector<EnvironmentRow> merged;
  merged.reserve(records.size() + rows.size());
  std::unordered_map<std::string, bool> seen;

  for (const auto &record : records) {
    if (record.envId.empty() || seen[record.envId])
      continue;
    merged.push_back(EnvironmentRowFromRecord(record));
    seen[record.envId] = true;
  }
  for (auto &row : rows) {
    if (!row.envId.empty() && seen[row.envId])
      continue;
    if (!row.envId.empty())
      seen[row.envId] = true;
    merged.push_back(std::move(row));
  }
  if (trimToLimit && limit > 0 &&
      merged.size() > static_cast<std::size_t>(limit)) {
    merged.resize(static_cast<std::size_t>(limit));
  }
  rows = std::move(merged);
}

void SortEnvironmentRowsByOperationTime(
    std::vector<EnvironmentRow> &rows,
    const std::unordered_map<std::string, std::string> &operationTimes) {
  std::stable_sort(
      rows.begin(), rows.end(),
      [&operationTimes](const EnvironmentRow &lhs,
                        const EnvironmentRow &rhs) {
        const auto lhsIt = operationTimes.find(lhs.envId);
        const auto rhsIt = operationTimes.find(rhs.envId);
        const bool lhsOperated =
            lhsIt != operationTimes.end() && !lhsIt->second.empty();
        const bool rhsOperated =
            rhsIt != operationTimes.end() && !rhsIt->second.empty();
        if (lhsOperated != rhsOperated)
          return lhsOperated;
        if (lhsOperated && lhsIt->second != rhsIt->second)
          return lhsIt->second > rhsIt->second;
        return false;
      });
}

EnvironmentPage ParseEnvironmentPage(const String &response) {
  EnvironmentPage page;
  const std::string json = response.Utf8();
  if (json.empty())
    return page;

  rapidjson::Document doc;
  if (doc.Parse(json.c_str(), json.size()).HasParseError()) {
    return page;
  }
  page.hasEmptyPagePayload = HasEmptyPagePayload(doc);

  const rapidjson::Value *pagination = FindPaginationObject(doc);
  if (pagination) {
    if (const auto *value =
            FindMember(*pagination, {"total", "totalCount", "count"})) {
      page.total = JsonValueToInt(*value, page.total);
      page.hasTotal = true;
    }
    if (const auto *value = FindMember(*pagination, {"pageSize", "size"})) {
      page.pageSize = JsonValueToInt(*value, page.pageSize);
    }
    if (const auto *value = FindMember(
            *pagination, {"currentPage", "pageIndex", "pageNo", "page"})) {
      page.currentPage = JsonValueToInt(*value, page.currentPage);
      page.hasCurrentPage = true;
    }
  }

  const auto *array = pagination ? FindDirectEnvironmentArray(*pagination)
                                 : FindEnvironmentArray(doc);
  if (!array || !array->IsArray())
    return page;

  page.hasEnvironmentArray = true;
  for (const auto &item : array->GetArray()) {
    page.rows.push_back(BuildEnvironmentRow(item));
  }
  if (page.pageSize <= 0)
    page.pageSize = kEnvironmentListPageSize;
  if (page.currentPage <= 0)
    page.currentPage = 1;
  return page;
}

std::string NonEmptyOrDash(const std::string &value) {
  return value;
}

std::string JoinIntList(const std::vector<int> &values) {
  std::ostringstream out;
  for (std::size_t index = 0; index < values.size(); ++index) {
    if (index > 0) {
      out << ",";
    }
    out << values[index];
  }
  return out.str();
}

bool IsSensitiveInitEchoKey(std::string_view key) {
  std::string lower(key);
  lower = ToLowerAscii(std::move(lower));
  return lower == "usersig" || lower == "token" ||
         lower == "accesstoken" || lower == "refreshtoken" ||
         lower == "appsecret" || lower == "secret" || lower == "cdk" ||
         lower == "cokey";
}

void RedactSensitiveInitEchoJson(
    rapidjson::Value &value, rapidjson::Document::AllocatorType &allocator) {
  if (value.IsArray()) {
    for (auto &item : value.GetArray()) {
      RedactSensitiveInitEchoJson(item, allocator);
    }
    return;
  }
  if (!value.IsObject()) {
    return;
  }

  static constexpr const char kRedacted[] = "***redacted***";
  for (auto it = value.MemberBegin(); it != value.MemberEnd(); ++it) {
    const std::string key(it->name.GetString(), it->name.GetStringLength());
    if (IsSensitiveInitEchoKey(key)) {
      it->value.SetString(kRedacted,
                          static_cast<rapidjson::SizeType>(sizeof(kRedacted) -
                                                           1),
                          allocator);
      continue;
    }

    if (ToLowerAscii(key) == "reqbody" && it->value.IsString()) {
      const std::string reqBody(it->value.GetString(),
                                it->value.GetStringLength());
      rapidjson::Document reqDoc;
      if (ParseJsonDocument(reqBody, reqDoc)) {
        RedactSensitiveInitEchoJson(reqDoc, reqDoc.GetAllocator());
        const std::string redactedReqBody = JsonToString(reqDoc, false);
        it->value.SetString(
            redactedReqBody.c_str(),
            static_cast<rapidjson::SizeType>(redactedReqBody.size()),
            allocator);
      }
      continue;
    }

    RedactSensitiveInitEchoJson(it->value, allocator);
  }
}

std::string BuildEnvironmentInitEchoJsonText() {
  if (!BroSDK::Get().IsInitialized()) {
    return "{\n  \"initialized\": false,\n  \"message\": \"SDK 初始化返回：未初始化\"\n}";
  }

  std::string json = BroSDK::Get().GetCachedInitResponseJson().Utf8();
  json = TrimUtf8(std::move(json));
  if (json.empty()) {
    return "{\n  \"initialized\": true,\n  \"message\": \"SDK 已初始化，但没有缓存初始化返回 JSON。\"\n}";
  }

  rapidjson::Document doc;
  if (!ParseJsonDocument(json, doc)) {
    return json;
  }

  RedactSensitiveInitEchoJson(doc, doc.GetAllocator());
  return JsonToString(doc, true);
}

std::string BuildEnvironmentInitEchoText() {
  if (!BroSDK::Get().IsInitialized()) {
    return "SDK 初始化返回：未初始化";
  }

  const BroSDK::InitResponse response = BroSDK::Get().GetCachedInitResponse();
  std::vector<std::string> parts;
  rapidjson::Document data;
  if (!response.dataJson.empty() &&
      ParseJsonDocument(response.dataJson.Utf8(), data) && data.IsObject()) {
    const std::string appId = FindDisplayField(data, {"appId"});
    if (!appId.empty()) {
      parts.push_back("appId=" + appId);
    }
  }
  if (response.code != 0) {
    parts.push_back("code=" + std::to_string(response.code));
  }
  if (!response.type.empty()) {
    parts.push_back("type=" + response.type.Utf8());
  }
  if (response.hasPort) {
    parts.push_back("port=" + std::to_string(response.port));
  }
  if (data.IsObject()) {
    const std::string sdkApiUrl = FindDisplayField(data, {"sdkApiUrl"});
    if (!sdkApiUrl.empty()) {
      parts.push_back("sdkApiUrl=" + sdkApiUrl);
    }
    if (const auto *loaded = FindMember(data, {"brwLoaded"});
        loaded && loaded->IsArray()) {
      parts.push_back("brwLoaded=" + std::to_string(loaded->Size()));
    }
  }
  if (!response.brwSupportedMajors.empty()) {
    parts.push_back("brwSupportedMajors=" +
                    JoinIntList(response.brwSupportedMajors));
  }
  if (!response.message.empty()) {
    std::string message = TrimUtf8(response.message.Utf8());
    constexpr std::size_t kMaxMessageChars = 80;
    if (message.size() > kMaxMessageChars) {
      message = message.substr(0, kMaxMessageChars) + "...";
    }
    if (!message.empty()) {
      parts.push_back("msg=" + message);
    }
  }
  if (parts.empty()) {
    parts.push_back("已初始化");
  }

  std::ostringstream out;
  out << "SDK 初始化返回：";
  for (std::size_t index = 0; index < parts.size(); ++index) {
    if (index > 0) {
      out << " · ";
    }
    out << parts[index];
  }
  return out.str();
}

std::string TabNameForMenuItem(const std::string &name) {
  if (name.empty())
    return {};
  std::string tabName = "tab";
  tabName.push_back(static_cast<char>(
      std::toupper(static_cast<unsigned char>(name.front()))));
  tabName.append(name.substr(1));
  return tabName;
}

const std::vector<std::pair<std::string, std::string>> &FeatureMenuItems() {
  static const std::vector<std::pair<std::string, std::string>> items = {
      {"basicFeatures", "tabBasicFeatures"},
      {"diagnostics", "tabDiagnostics"},
      {"capabilityTests", "tabCapabilityTests"},
      {"newFeatures", "tabNewFeatures"},
      {"developerTools", "tabDeveloperTools"},
  };
  return items;
}

const std::vector<std::pair<std::string, Localization::Language>> &
LanguageMenuItems() {
  static const std::vector<std::pair<std::string, Localization::Language>>
      items = {
          {"languageZhCN", Localization::Language::ZhCN},
          {"languageZhTW", Localization::Language::ZhTW},
          {"languageEnUS", Localization::Language::EnUS},
      };
  return items;
}

bool IsFeatureMenuItem(const std::string &name) {
  for (const auto &[itemName, _] : FeatureMenuItems()) {
    if (itemName == name)
      return true;
  }
  return false;
}

void LocalizeMenuItems(std::vector<wxui::MenuItemSpec> &items) {
  for (auto &item : items) {
    if (item.name == "basicFeatures") {
      item.text = L(Localization::TextId::MenuBasicFeatures);
    } else if (item.name == "diagnostics") {
      item.text = L(Localization::TextId::MenuDiagnostics);
    } else if (item.name == "capabilityTests") {
      item.text = L(Localization::TextId::MenuCapabilityTests);
    } else if (item.name == "newFeatures") {
      item.text = L(Localization::TextId::MenuNewFeatures);
    } else if (item.name == "developerTools") {
      item.text = L(Localization::TextId::MenuDeveloperTools);
    } else if (item.name == "about") {
      item.text = L(Localization::TextId::MenuAboutItem);
    } else if (item.name == "thirdParty") {
      item.text = L(Localization::TextId::MenuThirdParty);
    } else if (item.name == "languageZhCN") {
      item.text = L(Localization::TextId::MenuLanguageZhCN);
    } else if (item.name == "languageZhTW") {
      item.text = L(Localization::TextId::MenuLanguageZhTW);
    } else if (item.name == "languageEnUS") {
      item.text = L(Localization::TextId::MenuLanguageEnUS);
    }
    LocalizeMenuItems(item.items);
  }
}

struct StaticLocalizedText {
  const char *zhCN;
  const char *zhTW;
  const char *enUS;
};

const std::vector<StaticLocalizedText> &MainStaticTextCatalog() {
  static const std::vector<StaticLocalizedText> catalog = {
      {"能力验证", "能力驗證", "Capability Validation"},
      {"MCP能力测试", "MCP能力測試", "MCP Capability Test"},
      {"手动验证 /sdk/v1/mcp/env/{envId} 到 BroSDK CDP 工具链。",
       "手動驗證 /sdk/v1/mcp/env/{envId} 到 BroSDK CDP 工具鏈。",
       "Manually validate /sdk/v1/mcp/env/{envId} through BroSDK CDP tools."},
      {"等待输入 envId。", "等待輸入 envId。", "Waiting for envId."},
      {"连接", "連線", "Connection"},
      {"Session", "Session", "Session"},
      {"Health", "Health", "Health"},
      {"Initialize", "Initialize", "Initialize"},
      {"Tools", "Tools", "Tools"},
      {"Close Session", "Close Session", "Close Session"},
      {"Tool Call", "Tool Call", "Tool Call"},
      {"tool", "tool", "tool"},
      {"arguments JSON", "arguments JSON", "arguments JSON"},
      {"填入模板", "填入範本", "Fill Template"},
      {"刷新预览", "重新整理預覽", "Refresh Preview"},
      {"调用 Tool", "呼叫 Tool", "Call Tool"},
      {"请求预览", "請求預覽", "Request Preview"},
      {"initialize 后自动保存 Mcp-Session-Id；其他请求会带 session。",
       "initialize 後自動儲存 Mcp-Session-Id；其他請求會帶 session。",
       "After initialize, Mcp-Session-Id is saved and reused by later "
       "requests."},
      {"响应", "回應", "Response"},
      {"可复现的能力验证流程正在重新规划中。",
       "可重現的能力驗證流程正在重新規劃中。",
       "Reproducible capability validation flows are being redesigned."},
      {"BroSTU 会在这里重整 BroSDK 能力验证、用例执行与结果对比。",
       "BroSTU 會在這裡重整 BroSDK 能力驗證、案例執行與結果比對。",
       "BroSTU will regroup BroSDK capability validation, case execution, and "
       "result comparison here."},
      {"验证用例", "驗證案例", "Validation Cases"},
      {"结果对比", "結果比對", "Result Comparison"},
      {"自动化回归", "自動化回歸", "Automated Regression"},
      {"SDK 模块验证", "SDK 模組驗證", "SDK Module Validation"},
      {"验证 BroSDK 调用、参数和回调结果。",
       "驗證 BroSDK 呼叫、參數和回呼結果。",
       "Validate BroSDK calls, parameters, and callback results."},
      {"生命周期", "生命週期", "Lifecycle"},
      {"浏览器", "瀏覽器", "Browser"},
      {"环境", "環境", "Environment"},
      {"选择模块动作进行验证。", "選擇模組動作進行驗證。",
       "Choose a module action to validate."},
      {"参数与请求", "參數與請求", "Parameters & Request"},
      {"请求 JSON", "請求 JSON", "Request JSON"},
      {"请求 / 结果", "請求 / 結果", "Request / Result"},
      {"清空日志", "清空日誌", "Clear Log"},
      {"运行日志", "執行日誌", "Runtime Log"},
      {"只显示上报日志", "只顯示上報日誌", "Report Logs Only"},
      {"刷新 userSig", "刷新 userSig", "Refresh userSig"},
      {"记录所有页面操作、SDK 日志、SDK Callback 与 WebSocket 推送。",
       "記錄所有頁面操作、SDK 日誌、SDK Callback 與 WebSocket 推送。",
       "Records operations from all pages, SDK logs, SDK callbacks, and "
       "WebSocket pushes."},
      {"清空", "清空", "Clear"},
      {"搜索", "搜尋", "Search"},
      {"时间", "時間", "Time"},
      {"事件", "事件", "Event"},
      {"摘要", "摘要", "Summary"},
      {"基础功能", "基礎功能", "Basic Features"},
      {"环境列表和常用浏览器操作。", "環境清單和常用瀏覽器操作。",
       "Environment list and common browser operations."},
      {"浏览器环境", "瀏覽器環境", "Browser Environments"},
      {"从列表中打开、关闭、编辑和清理环境。",
       "從清單中開啟、關閉、編輯和清理環境。",
       "Open, close, edit, and cleanup environments from this list."},
      {"清理安装缓存", "清理安裝快取", "Cleanup Install Cache"},
      {"安装浏览器", "安裝瀏覽器", "Install Browser"},
      {"清理", "清理", "Cleanup"},
      {"SDK 初始化", "SDK 初始化", "SDK Init"},
      {"SDK 初始化返回：等待回显", "SDK 初始化回傳：等待回顯",
       "SDK init result: waiting"},
      {"初始化回显", "初始化回顯", "Init Echo"},
      {"SDK 运行时回显", "SDK 執行態回顯", "SDK Runtime Echo"},
      {"浏览器信息回显", "瀏覽器資訊回顯", "Browser Info Echo"},
      {"SDK 初始化返回", "SDK 初始化回傳", "SDK Init Result"},
      {"查看初始化回显", "查看初始化回顯", "View Init Echo"},
      {"右键环境项执行打开、关闭、信息、更新和销毁。",
       "右鍵環境項執行開啟、關閉、資訊、更新和銷毀。",
       "Right-click an environment to open, close, inspect, update, or destroy "
       "it."},
      {"环境 ID", "環境 ID", "Environment ID"},
      {"定位", "定位", "Locate"},
      {"清除", "清除", "Clear"},
      {"双击环境项可编辑本次验证参数。", "雙擊環境項可編輯本次驗證參數。",
       "Double-click an environment item to edit validation parameters."},
      {"双击环境项可同步 envId 到当前环境生命周期诊断字段。",
       "雙擊環境項可同步 envId 到目前環境生命週期診斷欄位。",
       "Double-click an environment item to sync envId into lifecycle "
       "diagnostic fields."},
      {"刷新", "重新整理", "Refresh"},
      {"正在读取已创建的浏览器环境...", "正在讀取已建立的瀏覽器環境...",
       "Reading created browser environments..."},
      {"环境 ID", "環境 ID", "Env ID"},
      {"环境 ID", "環境 ID", "Environment ID"},
      {"名称", "名稱", "Name"},
      {"状态", "狀態", "Status"},
      {"内核类型", "核心類型", "Engine"},
      {"内核", "核心", "Kernel"},
      {"版本", "版本", "Version"},
      {"主题", "主題", "Topic"},
      {"Bridge", "Bridge", "Bridge"},
      {"用户 ID", "使用者 ID", "User ID"},
      {"序号", "序號", "Serial"},
      {"批量启动", "批量啟動", "Batch Start"},
      {"启动前清理", "啟動前清理", "Clean First"},
      {"操作", "操作", "Action"},
      {"代理", "代理", "Proxy"},
      {"客户/分组", "客戶/分組", "Customer / Group"},
      {"创建时间", "建立時間", "Created At"},
      {"更新时间", "更新時間", "Updated At"},
      {"第 1 / 1 页 · 共 0 条 · 每页 20 条",
       "第 1 / 1 頁 · 共 0 筆 · 每頁 20 筆",
       "Page 1 / 1 · 0 total · 20 per page"},
      {"第 1 / 1 页 · 共 0 条 · 每页 10 条",
       "第 1 / 1 頁 · 共 0 筆 · 每頁 10 筆",
       "Page 1 / 1 · 0 total · 10 per page"},
      {"第 1 / 1 页 · 共 0 条", "第 1 / 1 頁 · 共 0 筆",
       "Page 1 / 1 · 0 total"},
      {"上一页", "上一頁", "Previous"},
      {"下一页", "下一頁", "Next"},
      {"SDK Info", "SDK 資訊", "SDK Info"},
      {"Shutdown", "關閉 SDK", "Shutdown"},
      {"Browser Info", "瀏覽器資訊", "Browser Info"},
      {"Install", "安裝", "Install"},
      {"Open", "開啟", "Open"},
      {"Close", "關閉", "Close"},
      {"Create", "建立", "Create"},
      {"Update", "更新", "Update"},
      {"Page", "分頁", "Page"},
      {"Destroy", "銷毀", "Destroy"},
      {"Update Token", "更新 Token", "Update Token"},

      {"模块诊断", "模組診斷", "Module Diagnostics"},
      {"按模块定位运行链路、环境状态和敏感数据边界。",
       "按模組定位執行鏈路、環境狀態和敏感資料邊界。",
       "Locate runtime paths, environment state, and sensitive-data boundaries "
       "by module."},
      {"当前项", "目前項目", "Current"},
      {"网络与代理", "網路與代理", "Network & Proxy"},
      {"诊断功能", "診斷功能", "Diagnostic Items"},
      {"诊断摘要", "診斷摘要", "Diagnostic Summary"},
      {"检查代理链路、出口连通性、DNS 与代理认证状态。",
       "檢查代理鏈路、出口連通性、DNS 與代理認證狀態。",
       "Checks proxy routing, egress connectivity, DNS, and proxy auth."},
      {"汇总 Cookies 与 Storage 的缓存、上传、脱敏和回调链路。",
       "彙總 Cookies 與 Storage 的快取、上傳、脫敏和回呼鏈路。",
       "Summarizes Cookies and Storage cache, upload, masking, and callbacks."},
      {"观察环境生命周期，聚合打开、关闭和状态回调。",
       "觀察環境生命週期，彙總開啟、關閉和狀態回呼。",
       "Observes environment lifecycle callbacks for open, close, and state."},
      {"验证 browser/open 请求参数、任务受理和打开成功回调。",
       "驗證 browser/open 請求參數、任務受理和開啟成功回呼。",
       "Validates browser/open parameters, task acceptance, and success "
       "callbacks."},
      {"验证 browser/close 请求参数、关闭任务和资源释放回调。",
       "驗證 browser/close 請求參數、關閉任務和資源釋放回呼。",
       "Validates browser/close parameters, close tasks, and release "
       "callbacks."},
      {"验证 userSig 更新、异步结果和后续请求可用性。",
       "驗證 userSig 更新、非同步結果和後續請求可用性。",
       "Validates userSig refresh, async result, and later request "
       "availability."},
      {"读取 SDK 初始化、版本、路径和运行态摘要。",
       "讀取 SDK 初始化、版本、路徑和執行態摘要。",
       "Reads SDK initialization, version, paths, and runtime summary."},
      {"读取浏览器内核、安装状态、环境进程和启动依赖摘要。",
       "讀取瀏覽器核心、安裝狀態、環境行程和啟動依賴摘要。",
       "Reads browser engine, install state, environment process, and launch "
       "dependencies."},
      {"选择左侧诊断项查看对应面板。", "選擇左側診斷項查看對應面板。",
       "Select a diagnostic item on the left to view its panel."},
      {"代理诊断", "代理診斷", "Proxy Diagnostics"},
      {"Proxy / bridge / 出口连通性", "Proxy / bridge / 出口連通性",
       "Proxy / bridge / egress connectivity"},
      {"链路范围", "鏈路範圍", "Scope"},
      {"系统代理、浏览器启动代理、Bridge SOCKS5、代理认证、DNS 解析。",
       "系統代理、瀏覽器啟動代理、Bridge SOCKS5、代理認證、DNS 解析。",
       "System proxy, browser launch proxy, Bridge SOCKS5, proxy auth, DNS "
       "resolution."},
      {"关注信号", "關注訊號", "Signals"},
      {"出口 IP、连接超时、认证失败、链式代理断点、回调错误码。",
       "出口 IP、連線逾時、認證失敗、鏈式代理斷點、回呼錯誤碼。",
       "Egress IP, timeouts, auth failures, proxy-chain breaks, callback error "
       "codes."},
      {"输出策略", "輸出策略", "Output Policy"},
      {"默认只展示摘要和错误线索，不展开代理凭据。",
       "預設只展示摘要和錯誤線索，不展開代理憑證。",
       "Shows summaries and error clues by default, without exposing proxy "
       "credentials."},
      {"链路快照", "鏈路快照", "Route Snapshot"},
      {"连通性检查", "連通性檢查", "Connectivity Check"},
      {"网络检测", "網路檢測", "Network Diagnostics"},
      {"NetworkDiagnostics / proxy bridge URL probe",
       "NetworkDiagnostics / proxy bridge URL probe",
       "NetworkDiagnostics / proxy bridge URL probe"},
      {"控件区", "控制區", "Controls"},
      {"代理", "代理", "Proxy"},
      {"代理桥", "代理橋", "Proxy Bridge"},
      {"实际请求 JSON", "實際請求 JSON", "Actual Request JSON"},
      {"左侧控件会实时生成 NetworkDiagnostics 请求 JSON。",
       "左側控制項會即時產生 NetworkDiagnostics 請求 JSON。",
       "Inputs on the left generate the NetworkDiagnostics request JSON live."},
      {"检测", "檢測", "Check"},
      {"诊断进度", "診斷進度", "Diagnostic Progress"},
      {"按执行阶段输出代理、Bridge、DNS、TCP、认证与 URL Probe 细节。",
       "按執行階段輸出代理、Bridge、DNS、TCP、認證與 URL Probe 細節。",
       "Prints proxy, Bridge, DNS, TCP, auth, and URL Probe details by stage."},
      {"开始检测", "開始檢測", "Start Check"},
      {"等待左侧参数。", "等待左側參數。", "Waiting for inputs."},

      {"Cookies & Storage", "Cookies & Storage", "Cookies & Storage"},
      {"缓存、上传、回调与脱敏检查", "快取、上傳、回呼與脫敏檢查",
       "Cache, upload, callback, and masking checks"},
      {"Cookies", "Cookies", "Cookies"},
      {"检查读取、加密、上传、回调触发与字段缺失；默认不展示原始值。",
       "檢查讀取、加密、上傳、回呼觸發與欄位缺失；預設不展示原始值。",
       "Checks read, encryption, upload, callback trigger, and missing fields; "
       "raw values stay hidden by default."},
      {"Storage", "Storage", "Storage"},
      {"检查 localStorage / sessionStorage 数据采集、缓存命中和上传状态。",
       "檢查 localStorage / sessionStorage 資料採集、快取命中和上傳狀態。",
       "Checks localStorage / sessionStorage collection, cache hits, and "
       "upload status."},
      {"安全边界", "安全邊界", "Safety Boundary"},
      {"仅输出条数、域名、大小、状态和错误摘要；原始敏感数据需显式授权。",
       "僅輸出筆數、網域、大小、狀態和錯誤摘要；原始敏感資料需明確授權。",
       "Outputs counts, domains, sizes, status, and error summaries; raw "
       "sensitive data requires explicit authorization."},
      {"Cookies 摘要", "Cookies 摘要", "Cookies Summary"},
      {"Storage 摘要", "Storage 摘要", "Storage Summary"},

      {"环境生命周期", "環境生命週期", "Environment Lifecycle"},
      {"环境生命周期管理", "環境生命週期管理",
       "Environment Lifecycle Management"},
      {"选择左侧子项执行 open / close / create / destroy / update。",
       "選擇左側子項執行 open / close / create / destroy / update。",
       "Select a child item on the left to run open / close / create / destroy "
       "/ update."},
      {"open / close / task / callback 聚合视图",
       "open / close / task / callback 彙總視圖",
       "Aggregated view for open / close / task / callback"},
      {"打开环境", "開啟環境", "Open Environment"},
      {"BrowserOpen 使用 envs 对象数组，envId 为字符串，urls 和 args "
       "均为可选数组。",
       "BrowserOpen 使用 envs 物件陣列，envId 為字串，urls 和 args "
       "均為選填陣列。",
       "BrowserOpen uses an envs object array; envId is a string, urls and "
       "args are optional arrays."},
      {"关注 envId、URL 列表、启动参数、请求受理、打开成功和失败回调。",
       "關注 envId、URL 清單、啟動參數、請求受理、開啟成功和失敗回呼。",
       "Tracks envId, URL list, launch arguments, request acceptance, and open "
       "success/failure callbacks."},
      {"关闭环境", "關閉環境", "Close Environment"},
      {"BrowserClose 使用 envs 字符串数组，最终完成以 browser-close-success "
       "回调为准。",
       "BrowserClose 使用 envs 字串陣列，最終完成以 browser-close-success "
       "回呼為準。",
       "BrowserClose uses an envs string array; final completion is confirmed "
       "by browser-close-success."},
      {"关注关闭请求、进程回收、Cookie/Storage 收尾上传和最终状态。",
       "關注關閉請求、行程回收、Cookie/Storage 收尾上傳和最終狀態。",
       "Tracks close requests, process cleanup, Cookie/Storage final uploads, "
       "and final state."},
      {"环境 CRUD", "環境 CRUD", "Environment CRUD"},
      {"Create / Destroy / Update 透传后端环境接口 JSON，结果同步返回。",
       "Create / Destroy / Update 透傳後端環境介面 JSON，結果同步回傳。",
       "Create / Destroy / Update pass backend environment JSON through and "
       "return synchronously."},
      {"异步任务", "非同步任務", "Async Task"},
      {"SDK 返回 reqId 代表任务已受理，最终状态以 native callback 为准。",
       "SDK 回傳 reqId 代表任務已受理，最終狀態以 native callback 為準。",
       "An SDK reqId means the task was accepted; final state comes from the "
       "native callback."},
      {"BrowserOpen / browser-open-success",
       "BrowserOpen / browser-open-success",
       "BrowserOpen / browser-open-success"},
      {"BrowserClose / browser-close-success",
       "BrowserClose / browser-close-success",
       "BrowserClose / browser-close-success"},
      {"输入环境 ID", "輸入環境 ID", "Environment ID"},
      {"输入打开环境 JSON", "輸入開啟環境 JSON", "Open JSON"},
      {"打开 URL", "開啟 URL", "Open URL"},
      {"启动参数", "啟動參數", "Launch Args"},
      {"实际请求 JSON", "實際請求 JSON", "Actual Request JSON"},
      {"左侧参数可生成草稿，打开时以这里的 JSON 为准。",
       "左側參數可產生草稿，開啟時以這裡的 JSON 為準。",
       "Use the left inputs to generate a draft; Open sends this JSON."},
      {"格式化 JSON", "格式化 JSON", "Format JSON"},
      {"验证 JSON", "驗證 JSON", "Validate JSON"},
      {"左侧输入会实时生成 BrowserOpen 请求 JSON。",
       "左側輸入會即時產生 BrowserOpen 請求 JSON。",
       "Inputs on the left generate the BrowserOpen request JSON live."},
      {"打开", "開啟", "Open"},
      {"输入关闭环境 JSON", "輸入關閉環境 JSON", "Close JSON"},
      {"关闭", "關閉", "Close"},
      {"创建环境", "建立環境", "Create Environment"},
      {"EnvCreate / 后端环境创建参数", "EnvCreate / 後端環境建立參數",
       "EnvCreate / backend create parameters"},
      {"输入创建参数", "輸入建立參數", "Create Parameters"},
      {"主题", "主題", "Topic"},
      {"控件区", "控制區", "Controls"},
      {"环境名称", "環境名稱", "Environment Name"},
      {"用户 ID", "使用者 ID", "User ID"},
      {"代理", "代理", "Proxy"},
      {"代理桥", "代理橋", "Proxy Bridge"},
      {"地区", "地區", "Region"},
      {"IP 通道", "IP 通道", "IP Channel"},
      {"系统", "系統", "System"},
      {"内核", "核心", "Kernel"},
      {"版本", "版本", "Version"},
      {"时区", "時區", "Timezone"},
      {"语言", "語言", "Language"},
      {"刷新 JSON", "重新整理 JSON", "Refresh JSON"},
      {"最终请求 JSON", "最終請求 JSON", "Final Request JSON"},
      {"左侧控件会实时生成 CreateEnv 请求 JSON。",
       "左側控制項會即時產生 CreateEnv 請求 JSON。",
       "Controls on the left generate the CreateEnv request JSON live."},
      {"创建", "建立", "Create"},
      {"销毁环境", "銷毀環境", "Destroy Environment"},
      {"EnvDestroy / envId 或 envIds", "EnvDestroy / envId 或 envIds",
       "EnvDestroy / envId or envIds"},
      {"销毁", "銷毀", "Destroy"},
      {"输入销毁环境 JSON", "輸入銷毀環境 JSON", "Destroy JSON"},
      {"更新环境", "更新環境", "Update Environment"},
      {"EnvUpdate / 后端环境更新参数", "EnvUpdate / 後端環境更新參數",
       "EnvUpdate / backend update parameters"},
      {"更新", "更新", "Update"},
      {"输入更新环境 JSON", "輸入更新環境 JSON", "Update JSON"},
      {"browser/open 参数与回调诊断", "browser/open 參數與回呼診斷",
       "browser/open parameter and callback diagnostics"},
      {"必看参数", "必看參數", "Key Parameters"},
      {"envId 按字符串处理；URL 只允许 http / https；启动参数需限制范围。",
       "envId 按字串處理；URL 只允許 http / https；啟動參數需限制範圍。",
       "envId is treated as a string; URLs allow http / https only; launch "
       "arguments must be bounded."},
      {"成功信号", "成功訊號", "Success Signals"},
      {"请求受理、浏览器进程创建、端口可达、browser-open-success 回调。",
       "請求受理、瀏覽器行程建立、連接埠可達、browser-open-success 回呼。",
       "Request accepted, browser process created, port reachable, "
       "browser-open-success callback."},
      {"失败线索", "失敗線索", "Failure Clues"},
      {"环境不存在、代理不可用、内核缺失、端口占用、回调超时。",
       "環境不存在、代理不可用、核心缺失、連接埠占用、回呼逾時。",
       "Missing environment, unavailable proxy, missing engine, port in use, "
       "callback timeout."},
      {"browser/close 收尾与资源释放诊断", "browser/close 收尾與資源釋放診斷",
       "browser/close finalization and resource-release diagnostics"},
      {"关闭范围", "關閉範圍", "Close Scope"},
      {"按 envId 关闭目标环境；批量关闭需限制环境数量和任务并发。",
       "按 envId 關閉目標環境；批次關閉需限制環境數量和任務併發。",
       "Closes the target environment by envId; batch close must limit count "
       "and concurrency."},
      {"收尾观察", "收尾觀察", "Finalization"},
      {"关闭回调、进程退出、缓存上传、端口释放、任务状态落库。",
       "關閉回呼、行程退出、快取上傳、連接埠釋放、任務狀態落庫。",
       "Close callback, process exit, cache upload, port release, task-state "
       "persistence."},
      {"异常线索", "異常線索", "Exception Clues"},
      {"环境未运行、进程拒绝退出、上传阻塞、重复关闭请求。",
       "環境未執行、行程拒絕退出、上傳阻塞、重複關閉請求。",
       "Environment not running, process refuses exit, upload blocked, "
       "duplicate close request."},

      {"Token 更新", "Token 更新", "Token Update"},
      {"userSig 刷新和后续鉴权诊断", "userSig 刷新和後續鑑權診斷",
       "userSig refresh and follow-up auth diagnostics"},
      {"输入约束", "輸入約束", "Input Constraints"},
      {"userSig 非空，长度控制在 32KB 内，日志默认不输出完整 token。",
       "userSig 非空，長度控制在 32KB 內，日誌預設不輸出完整 token。",
       "userSig must be non-empty and within 32KB; logs do not print the full "
       "token by default."},
      {"请求受理、sdk-token-update-success 回调、后续接口鉴权通过。",
       "請求受理、sdk-token-update-success 回呼、後續介面鑑權通過。",
       "Request accepted, sdk-token-update-success callback, later API auth "
       "succeeds."},
      {"过期 token、签名错误、网络错误、SDK 未初始化。",
       "過期 token、簽章錯誤、網路錯誤、SDK 未初始化。",
       "Expired token, signature error, network error, SDK not initialized."},

      {"SDK 信息", "SDK 資訊", "SDK Information"},
      {"初始化、版本、路径与运行态摘要", "初始化、版本、路徑與執行態摘要",
       "Initialization, version, paths, and runtime summary"},
      {"基础信息", "基礎資訊", "Basic Info"},
      {"SDK 版本、动态库路径、工作目录、本地端口、初始化状态。",
       "SDK 版本、動態函式庫路徑、工作目錄、本機連接埠、初始化狀態。",
       "SDK version, dynamic library path, work dir, local port, "
       "initialization state."},
      {"运行状态", "執行狀態", "Runtime State"},
      {"线程、任务队列、回调注册、最近错误和配置摘要。",
       "執行緒、任務佇列、回呼註冊、最近錯誤和設定摘要。",
       "Threads, task queues, callback registration, recent errors, and config "
       "summary."},
      {"展示路径与状态，不输出 token、cookie 或 storage 原始内容。",
       "展示路徑與狀態，不輸出 token、cookie 或 storage 原始內容。",
       "Shows paths and state without outputting raw token, cookie, or storage "
       "content."},

      {"Browser 信息", "Browser 資訊", "Browser Information"},
      {"浏览器内核、安装状态和运行依赖", "瀏覽器核心、安裝狀態和執行依賴",
       "Browser engine, install state, and runtime dependencies"},
      {"内核状态", "核心狀態", "Engine State"},
      {"浏览器版本、安装路径、可执行文件、组件完整性。",
       "瀏覽器版本、安裝路徑、可執行檔、元件完整性。",
       "Browser version, install path, executable, and component integrity."},
      {"运行依赖", "執行依賴", "Runtime Dependencies"},
      {"端口分配、用户数据目录、GPU/沙箱参数、平台依赖库。",
       "連接埠分配、使用者資料目錄、GPU/沙箱參數、平台依賴庫。",
       "Port allocation, user data dir, GPU/sandbox flags, and platform "
       "libraries."},
      {"内核缺失、权限不足、目录锁定、端口占用、平台组件缺失。",
       "核心缺失、權限不足、目錄鎖定、連接埠占用、平台元件缺失。",
       "Missing engine, insufficient permissions, locked directory, port in "
       "use, missing platform component."},
      {"安装浏览器", "安裝瀏覽器", "Install Browser"},
      {"sdk_browser_install / BrowserInstall",
       "sdk_browser_install / BrowserInstall",
       "sdk_browser_install / BrowserInstall"},
      {"选择 SDK 初始化返回的可安装内核版本，然后发起安装任务。",
       "選擇 SDK 初始化回傳的可安裝核心版本，然後發起安裝任務。",
       "Select an installable engine version returned by SDK init, then start "
       "installation."},
      {"内核版本", "核心版本", "Engine Version"},
      {"安装", "安裝", "Install"},
      {"安装请求", "安裝請求", "Install Request"},
      {"请求受理后，下载、解压、校验与最终结果以 SDK Callback 为准。",
       "請求受理後，下載、解壓、校驗與最終結果以 SDK Callback 為準。",
       "After acceptance, download, extraction, validation, and final status "
       "come from SDK callbacks."},
      {"安装进度", "安裝進度", "Install Progress"},
      {"下载、解压和校验进度来自 SDK Callback。",
       "下載、解壓和校驗進度來自 SDK Callback。",
       "Download, extraction, and validation progress comes from SDK "
       "callbacks."},
      {"等待选择版本。", "等待選擇版本。", "Waiting for a version."},
      {"SDK 初始化结果未返回 brwSupportedMajors，无法生成安装版本列表。",
       "SDK 初始化結果未回傳 brwSupportedMajors，無法產生安裝版本清單。",
       "SDK init did not return brwSupportedMajors, so the install version "
       "list cannot be generated."},

      {"时间", "時間", "Time"},
      {"事件", "事件", "Event"},
      {"摘要", "摘要", "Summary"},
      {"tabNewFeatures", "新能力展示", "New Capability Showcase"},
      {"tabDeveloperTools", "開發者工具", "Developer Tooling"},
      {"即将点亮", "即將點亮", "Lighting Up Soon"},
      {"更完整的能力预览、场景示例和自动化体验正在准备中。",
       "更完整的能力預覽、場景範例和自動化體驗正在準備中。",
       "Richer capability previews, scenario examples, and automation "
       "experiences are being prepared."},
      {"敬请期待", "敬請期待", "Coming Soon"},
      {"BroSTU 会在这里呈现 BroSDK 新能力、示例流程与发布进度。",
       "BroSTU 會在這裡呈現 BroSDK 新能力、範例流程與發布進度。",
       "BroSTU will present new BroSDK capabilities, sample flows, and release "
       "progress here."},
      {"能力路线图", "能力路線圖", "Capability Roadmap"},
      {"场景示例", "場景範例", "Scenario Examples"},
      {"自动化体验", "自動化體驗", "Automation Experience"},
      {"即将开放", "即將開放", "Opening Soon"},
      {"调试控制台、请求模板、事件追踪和开发辅助工具正在打磨中。",
       "除錯主控台、請求範本、事件追蹤和開發輔助工具正在打磨中。",
       "Debug console, request templates, event tracing, and developer helpers "
       "are being refined."},
      {"这里将成为排查、调试和集成 BroSDK 的开发工作台。",
       "這裡將成為排查、除錯和整合 BroSDK 的開發工作台。",
       "This will become the developer workspace for inspecting, debugging, "
       "and integrating BroSDK."},
      {"请求模板", "請求範本", "Request Templates"},
      {"事件追踪", "事件追蹤", "Event Tracing"},
      {"诊断辅助", "診斷輔助", "Diagnostic Helpers"},
      {"就绪", "就緒", "Ready"},
  };
  return catalog;
}

std::string StaticTextForCurrentLanguage(const std::string &value) {
  if (value.empty())
    return {};
  for (const auto &entry : MainStaticTextCatalog()) {
    if (value == entry.zhCN || value == entry.zhTW || value == entry.enUS) {
      return LocalizedCopy(entry.zhCN, entry.zhTW, entry.enUS);
    }
  }
  return {};
}

void ApplyStaticControlTextLocalization(wxui::Control *control) {
  if (!control)
    return;
  const std::string replacement =
      StaticTextForCurrentLanguage(control->GetText());
  if (!replacement.empty() && replacement != control->GetText()) {
    control->SetText(replacement);
  }

  if (auto *container = dynamic_cast<wxui::Container *>(control)) {
    for (const auto &child : container->GetChildren()) {
      ApplyStaticControlTextLocalization(child.get());
    }
  }
}

void ApplyTreeNodeTextLocalization(wxui::TreeNode *node) {
  if (!node)
    return;
  const std::string replacement = StaticTextForCurrentLanguage(node->GetText());
  if (!replacement.empty() && replacement != node->GetText()) {
    node->SetText(replacement);
  }
  for (const auto &child : node->GetTreeChildren()) {
    ApplyTreeNodeTextLocalization(child.get());
  }
}

void ApplyTreeTextLocalization(wxui::TreeView *tree) {
  if (!tree)
    return;
  for (const auto &root : tree->GetRoots()) {
    ApplyTreeNodeTextLocalization(root.get());
  }
  tree->DoLayout(tree->GetRect());
  tree->Invalidate();
}

} // namespace

MainFrame::MainFrame(const wxui::FrameSpec &frameSpec)
    : wxui::SdiFrame(FrameShellSpec(frameSpec)), frameSpec_(frameSpec) {
  ApplyNativeFrameChrome(this);
  ResourceBundle::ApplyAppIcon(this);
  ApplyLocalization();
  BuildNativeSystemMenu();
  BuildContentPanel();
  FontManager::ApplyToWindow(this);
  Bind(wxEVT_SIZE, [this](wxSizeEvent &event) {
    event.Skip();
    RefreshClientChromeLayout();
    CallAfter([this] { RefreshClientChromeLayout(); });
  });
  Bind(wxEVT_SHOW, [this](wxShowEvent &event) {
    event.Skip();
    if (event.IsShown()) {
      RefreshClientChromeLayout();
      CallAfter([this] { RefreshClientChromeLayout(); });
    }
  });
  Bind(wxEVT_TIMER, &MainFrame::OnStartupLayoutTimer, this);
  Bind(wxEVT_CLOSE_WINDOW, &MainFrame::OnCloseWindow, this);
}

MainFrame::~MainFrame() {
  shutdownRequested_.store(true);
  if (asyncUiEnabled_) {
    asyncUiEnabled_->store(false);
  }
  if (frameAlive_) {
    frameAlive_->store(false);
  }
  JoinEnvironmentCacheSyncThread();
  for (auto *timer : startupLayoutTimers_) {
    if (timer) {
      timer->Stop();
      delete timer;
    }
  }
  startupLayoutTimers_.clear();
  BroSDK::Get().SetResultEventHandler(nullptr);
  BroSDK::Get().SetLogEventHandler(nullptr);
}

bool MainFrame::IsShutdownRequested() const {
  return shutdownRequested_.load() || closeInProgress_.load() ||
         closeDestroying_.load();
}

void MainFrame::JoinEnvironmentCacheSyncThread() {
  if (environmentCacheSyncThread_.joinable()) {
    environmentCacheSyncThread_.join();
  }
}

template <class Fn>
void MainFrame::CallAfterIfAlive(
    const std::shared_ptr<std::atomic_bool> &asyncUiEnabled, Fn &&fn) {
  wxTheApp->CallAfter(
      [asyncUiEnabled, fn = std::forward<Fn>(fn)]() mutable {
        if (!asyncUiEnabled || !asyncUiEnabled->load()) {
          return;
        }
        fn();
      });
}

void MainFrame::OnCloseWindow(wxCloseEvent &event) {
  if (closeDestroying_.load()) {
    event.Skip();
    return;
  }

  if (closeInProgress_.load()) {
    if (event.CanVeto())
      event.Veto();
    return;
  }

  closeInProgress_.store(true);
  shutdownRequested_.store(true);
  if (asyncUiEnabled_) {
    asyncUiEnabled_->store(false);
  }
  if (event.CanVeto())
    event.Veto();

  BroSDK::Get().SetResultEventHandler(nullptr);
  BroSDK::Get().SetLogEventHandler(nullptr);
  for (auto *timer : startupLayoutTimers_) {
    if (timer)
      timer->Stop();
  }
  Hide();

  auto *frame = this;
  auto asyncUiEnabled = asyncUiEnabled_;
  auto frameAlive = frameAlive_;
  std::thread([frame, asyncUiEnabled, frameAlive]() {
    frame->JoinEnvironmentCacheSyncThread();
    BroSDK::Get().Shutdown();
    wxTheApp->CallAfter([frame, asyncUiEnabled, frameAlive] {
      if (!frameAlive || !frameAlive->load() || !asyncUiEnabled ||
          asyncUiEnabled->load()) {
        return;
      }
      frame->closeDestroying_.store(true);
      frame->Destroy();
    });
  }).detach();
}

void MainFrame::BuildNativeSystemMenu() {
  menuIds_.clear();
  if (!kUseNativeMenuBar) {
    return;
  }

  SetMenuBar(wxui::BuildMenuBar(frameSpec_.menus, &menuIds_));

  for (const auto &[name, id] : menuIds_) {
    if (name == "about") {
      Bind(wxEVT_MENU, [this](wxCommandEvent &) { OnAbout(); }, id);
      continue;
    }
    if (name == "thirdParty") {
      Bind(wxEVT_MENU, [this](wxCommandEvent &) { OnThirdParty(); }, id);
      continue;
    }
    if (name == "languageZhCN") {
      Bind(
          wxEVT_MENU,
          [this](wxCommandEvent &) {
            SetLanguage(Localization::Language::ZhCN);
          },
          id);
      continue;
    }
    if (name == "languageZhTW") {
      Bind(
          wxEVT_MENU,
          [this](wxCommandEvent &) {
            SetLanguage(Localization::Language::ZhTW);
          },
          id);
      continue;
    }
    if (name == "languageEnUS") {
      Bind(
          wxEVT_MENU,
          [this](wxCommandEvent &) {
            SetLanguage(Localization::Language::EnUS);
          },
          id);
      continue;
    }

    if (IsFeatureMenuItem(name)) {
      const std::string tabName = TabNameForMenuItem(name);
      Bind(
          wxEVT_MENU,
          [this, tabName](wxCommandEvent &) { SelectFeaturePage(tabName); },
          id);
    }
  }
  if (mainTabs_) {
    UpdateNativeFeatureMenuState(mainTabs_->GetSelectedItem());
  }
  UpdateNativeLanguageMenuState();
}

void MainFrame::BuildContentPanel() {
  uiMgr_ = EnsureUiManager();

  std::string contentError;
  if (!wxui::LoadUiContent(uiMgr_, ResourceBundle::ResourceRoot(),
                           ResourceBundle::LoadBinary, frameSpec_.xml,
                           &contentError)) {
    wxLogError("MainFrame: %s", contentError.c_str());
  }

  FontManager::ApplyToWindow(uiMgr_);
  mainTabs_ = dynamic_cast<wxui::TabLayout *>(uiMgr_->FindControl("mainTabs"));
  xmlFrameNav_ = uiMgr_->FindControl("xmlFrameNav");
  navBasicFeatures_ =
      dynamic_cast<wxui::Option *>(uiMgr_->FindControl("navBasicFeatures"));
  navCapabilityTests_ =
      dynamic_cast<wxui::Option *>(uiMgr_->FindControl("navCapabilityTests"));
  navDiagnostics_ =
      dynamic_cast<wxui::Option *>(uiMgr_->FindControl("navDiagnostics"));
  navNewFeatures_ =
      dynamic_cast<wxui::Option *>(uiMgr_->FindControl("navNewFeatures"));
  navDeveloperTools_ =
      dynamic_cast<wxui::Option *>(uiMgr_->FindControl("navDeveloperTools"));
  diagnosticsTree_ =
      dynamic_cast<wxui::TreeView *>(uiMgr_->FindControl("diagnosticTree"));
  diagnosticsTabs_ =
      dynamic_cast<wxui::TabLayout *>(uiMgr_->FindControl("diagnosticTabs"));
  sharedLog_ = dynamic_cast<wxui::List *>(uiMgr_->FindControl("sharedLog"));
  sharedLogSearchEdit_ =
      dynamic_cast<wxui::Edit *>(uiMgr_->FindControl("sharedLogSearchKeyword"));
  sharedLogReportOnlyOption_ =
      dynamic_cast<wxui::Option *>(uiMgr_->FindControl("sharedLogReportOnly"));
  sharedLogStatusLabel_ = uiMgr_->FindControl("sharedLogStatus");
  diagnosticTitleLabel_ = uiMgr_->FindControl("diagnosticPageTitle");
  diagnosticStatusLabel_ = uiMgr_->FindControl("diagnosticPageStatus");
  diagNetDiagProgress_ = dynamic_cast<wxui::Progress *>(
      uiMgr_->FindControl("diagNetDiagProgress"));
  diagNetDiagProgressPercentLabel_ =
      uiMgr_->FindControl("diagNetDiagProgressPercent");
  diagNetDiagProgressLabel_ = uiMgr_->FindControl("diagNetDiagProgressLabel");
  diagNetDiagTrace_ =
      dynamic_cast<wxui::RichEdit *>(uiMgr_->FindControl("diagNetDiagTrace"));
  diagBrowserInstallCoreList_ = dynamic_cast<wxui::List *>(
      uiMgr_->FindControl("diagBrowserInstallCoreList"));
  diagBrowserInstallProgress_ = dynamic_cast<wxui::Progress *>(
      uiMgr_->FindControl("diagBrowserInstallProgress"));
  diagBrowserInstallProgressPercentLabel_ =
      uiMgr_->FindControl("diagBrowserInstallProgressPercent");
  diagBrowserInstallProgressLabel_ =
      uiMgr_->FindControl("diagBrowserInstallProgressLabel");
  diagEnvCommandMethodCombo_ = dynamic_cast<wxui::Combo *>(
      uiMgr_->FindControl("diagEnvCommandMethod"));
  diagEnvCommandParamsEditor_ = dynamic_cast<wxui::RichEdit *>(
      uiMgr_->FindControl("diagEnvCommandParams"));
  diagEnvCommandRequestEditor_ = dynamic_cast<wxui::RichEdit *>(
      uiMgr_->FindControl("diagEnvCommandRequestJson"));
  diagEnvCommandResultEditor_ = dynamic_cast<wxui::RichEdit *>(
      uiMgr_->FindControl("diagEnvCommandResult"));
  moduleEnvIdEdit_ =
      dynamic_cast<wxui::Edit *>(uiMgr_->FindControl("moduleEnvId"));
  moduleUrlEdit_ = dynamic_cast<wxui::Edit *>(uiMgr_->FindControl("moduleUrl"));
  moduleTokenEdit_ =
      dynamic_cast<wxui::Edit *>(uiMgr_->FindControl("moduleToken"));
  moduleRequestEditor_ =
      dynamic_cast<wxui::RichEdit *>(uiMgr_->FindControl("moduleRequestJson"));
  moduleResultLog_ =
      dynamic_cast<wxui::RichEdit *>(uiMgr_->FindControl("moduleResultLog"));
  moduleStatusLabel_ = uiMgr_->FindControl("moduleValidationStatus");
  mcpEnvIdEdit_ =
      dynamic_cast<wxui::Edit *>(uiMgr_->FindControl("mcpEnvId"));
  mcpSessionIdEdit_ =
      dynamic_cast<wxui::Edit *>(uiMgr_->FindControl("mcpSessionId"));
  mcpSuiteCombo_ =
      dynamic_cast<wxui::Combo *>(uiMgr_->FindControl("mcpSuite"));
  mcpUploadFixtureEdit_ =
      dynamic_cast<wxui::Edit *>(uiMgr_->FindControl("mcpUploadFixture"));
  mcpCaseList_ =
      dynamic_cast<wxui::List *>(uiMgr_->FindControl("mcpCaseList"));
  mcpCaseDetailEditor_ = dynamic_cast<wxui::RichEdit *>(
      uiMgr_->FindControl("mcpCaseDetail"));
  mcpManualScopeCombo_ =
      dynamic_cast<wxui::Combo *>(uiMgr_->FindControl("mcpManualScope"));
  mcpMatrixSummaryLabel_ = uiMgr_->FindControl("mcpMatrixSummary");
  mcpFailedOnlyOption_ =
      dynamic_cast<wxui::Option *>(uiMgr_->FindControl("mcpFailedOnly"));
  mcpToolCombo_ =
      dynamic_cast<wxui::Combo *>(uiMgr_->FindControl("mcpToolName"));
  mcpArgumentsEditor_ = dynamic_cast<wxui::RichEdit *>(
      uiMgr_->FindControl("mcpArgumentsJson"));
  mcpScriptPathEdit_ =
      dynamic_cast<wxui::Edit *>(uiMgr_->FindControl("mcpScriptPath"));
  mcpScriptArgsEditor_ =
      dynamic_cast<wxui::RichEdit *>(uiMgr_->FindControl("mcpScriptArgs"));
  mcpRequestEditor_ = dynamic_cast<wxui::RichEdit *>(
      uiMgr_->FindControl("mcpRequestPreview"));
  mcpResponseEditor_ =
      dynamic_cast<wxui::RichEdit *>(uiMgr_->FindControl("mcpResponseJson"));
  mcpStatusLabel_ = uiMgr_->FindControl("mcpTestStatus");
  environmentList_ =
      dynamic_cast<wxui::List *>(uiMgr_->FindControl("environmentList"));
  environmentInitEchoLabel_ = uiMgr_->FindControl("environmentInitEcho");
  environmentListStatus_ = uiMgr_->FindControl("capabilityEnvListStatus");
  environmentListPageInfo_ = uiMgr_->FindControl("environmentListPageInfo");
  environmentSearchEnvIdEdit_ =
      dynamic_cast<wxui::Edit *>(uiMgr_->FindControl("environmentSearchEnvId"));

  sharedLogController_.SetMaxRows(kMaxSharedLogRows);
  sharedLogController_.Attach(this, sharedLog_, sharedLogStatusLabel_);
  if (sharedLogReportOnlyOption_) {
    sharedLogReportOnlyOption_->SetSelected(true);
    sharedLogController_.SetShowReportLogsOnly(
        sharedLogReportOnlyOption_->IsSelected());
    sharedLogReportOnlyOption_->Bind("click", [this](const wxui::NotifyEvent &) {
      sharedLogController_.SetShowReportLogsOnly(
          sharedLogReportOnlyOption_->IsSelected());
      RequestUiLayoutRefresh();
    });
  }
  if (sharedLogSearchEdit_) {
    sharedLogSearchEdit_->Bind("valuechanged",
                               [this](const wxui::NotifyEvent &) {
                                 sharedLogController_.SetFilterKeyword(
                                     sharedLogSearchEdit_->GetValueUtf8());
                                 RequestUiLayoutRefresh();
                               });
  }
  if (auto *clearSearch = uiMgr_->FindControl("btnSharedClearSearch")) {
    clearSearch->Bind("click", [this](const wxui::NotifyEvent &) {
      if (sharedLogSearchEdit_) {
        sharedLogSearchEdit_->SetValue(std::string_view{});
      }
      sharedLogController_.SetFilterKeyword({});
      RequestUiLayoutRefresh();
    });
  }
  if (auto *clear = uiMgr_->FindControl("btnSharedClearLog")) {
    clear->Bind("click", [this](const wxui::NotifyEvent &) {
      sharedLogController_.Clear();
      if (moduleResultLog_)
        moduleResultLog_->Clear();
      AppendSharedLog("系统", "== 日志 ==\n运行日志已清空。");
      SetModuleStatus("运行日志已清空。");
    });
  }

  BindFrameControls();
  BindDiagnosticsControls();
  BindCapabilityTestControls();
  BindMcpTestControls();
  PopulateDefaultModuleRequest();
  PopulateMcpTestControls();
  RestoreSuccessfulParameters();
  BroSDK::Get().SetResultEventHandler([this](const BroSDK::Result &result) {
    CallAfterIfAlive(asyncUiEnabled_,
                     [this, result] { OnModuleValidationEvent(result); });
  });
  BroSDK::Get().SetLogEventHandler([this](const BroSDK::LogEvent &event) {
    CallAfterIfAlive(asyncUiEnabled_,
                     [this, event] { AppendSdkLog(event); });
  });
  RegisterCookiesStorageCallback();
  if (auto *refresh = uiMgr_->FindControl("btnRefreshEnvList")) {
    refresh->Bind("click", [this](const wxui::NotifyEvent &) {
      environmentCacheSynced_ = false;
      environmentListPage_ = 1;
      SyncEnvironmentCacheWithOnline(true, true);
    });
  }
  if (auto *sync = uiMgr_->FindControl("btnSyncEnvCache")) {
    environmentSyncButton_ = sync;
    sync->Bind("click", [this](const wxui::NotifyEvent &) {
      SyncEnvironmentCacheWithOnline(true, true);
    });
  }
  if (auto *batchOpen = uiMgr_->FindControl("btnBatchOpenSelectedEnvs")) {
    environmentBatchOpenButton_ = batchOpen;
    batchOpen->SetEnabled(kEnvironmentListBatchOpenEnabled &&
                          !diagnosticEnvironmentActionRunning_);
    batchOpen->Bind("click", [this](const wxui::NotifyEvent &) {
      RunEnvironmentListBatchOpen();
    });
  }
  if (auto *initEcho = uiMgr_->FindControl("btnShowSdkInitEcho")) {
    initEcho->Bind("click", [this](const wxui::NotifyEvent &) {
      ShowSdkInitEchoDialog();
    });
  }
  if (auto *openWorkDir = uiMgr_->FindControl("btnOpenWorkDir")) {
    openWorkDir->Bind("click", [this](const wxui::NotifyEvent &) {
      OpenWorkDir();
    });
  }
  if (auto *sdkInfoEcho = uiMgr_->FindControl("btnShowSdkInfoEcho")) {
    sdkInfoEcho->Bind("click", [this](const wxui::NotifyEvent &) {
      ShowSdkInfoEchoDialog();
    });
  }
  if (auto *sdkBrowserInfoEcho =
          uiMgr_->FindControl("btnShowSdkBrowserInfoEcho")) {
    sdkBrowserInfoEcho->Bind("click", [this](const wxui::NotifyEvent &) {
      ShowSdkBrowserInfoEchoDialog();
    });
  }
  if (auto *browserInstall = uiMgr_->FindControl("btnShowBrowserInstall")) {
    browserInstall->Bind("click", [this](const wxui::NotifyEvent &) {
      ShowBrowserInstallDialog();
    });
  }
  if (auto *browserCacheCleanup =
          uiMgr_->FindControl("btnShowBrowserInstallCacheCleanup")) {
    browserCacheCleanup->Bind("click", [this](const wxui::NotifyEvent &) {
      ShowBrowserInstallCacheCleanupDialog();
    });
  }
  if (auto *create = uiMgr_->FindControl("btnShowEnvCreate")) {
    create->Bind("click", [this](const wxui::NotifyEvent &) {
      ShowEnvironmentCreateDialog();
    });
  }
  if (auto *cleanup = uiMgr_->FindControl("btnCleanupEnvCache")) {
    cleanup->Bind("click", [this](const wxui::NotifyEvent &) {
      ShowEnvironmentCleanupDialog();
    });
  }
  environmentSearchButton_ = uiMgr_->FindControl("btnSearchEnvList");
  if (environmentSearchButton_) {
    environmentSearchButton_->Bind("click", [this](const wxui::NotifyEvent &) {
      SearchEnvironmentListByEnvId();
    });
  }
  environmentClearSearchButton_ = uiMgr_->FindControl("btnClearEnvSearch");
  if (environmentClearSearchButton_) {
    environmentClearSearchButton_->Bind(
        "click",
        [this](const wxui::NotifyEvent &) { ClearEnvironmentListSearch(); });
  }
  userSigRefreshButton_ = uiMgr_->FindControl("btnRefreshUserSig");
  if (userSigRefreshButton_) {
    userSigRefreshButton_->SetEnabled(!userSigRefreshRunning_);
    userSigRefreshButton_->Bind("click", [this](const wxui::NotifyEvent &) {
      ShowUserSigRefreshDialog();
    });
  }
  prevEnvironmentPageButton_ = uiMgr_->FindControl("btnPrevEnvPage");
  if (prevEnvironmentPageButton_) {
    prevEnvironmentPageButton_->Bind(
        "click",
        [this](const wxui::NotifyEvent &) { ChangeEnvironmentListPage(-1); });
  }
  nextEnvironmentPageButton_ = uiMgr_->FindControl("btnNextEnvPage");
  if (nextEnvironmentPageButton_) {
    nextEnvironmentPageButton_->Bind(
        "click",
        [this](const wxui::NotifyEvent &) { ChangeEnvironmentListPage(1); });
  }
  UpdateEnvironmentInitEcho();
  RefreshEnvironmentList();

  ApplyLocalization();
  UpdateEnvironmentInitEcho();
  ApplyPlatformLayoutPolicy();
  SelectNavButton(mainTabs_ ? mainTabs_->GetSelectedItem() : "tabHome");
  UpdateMainStatus();
  RefreshClientChromeLayout();
}

void MainFrame::RegisterCookiesStorageCallback() {
  BroSDK::Result result;
  if (BroSDK::Get().RegisterCookiesStorageCallback(
          &NativeCookiesStorageCallback, nullptr, &result)) {
    AppendSharedLog("系统", "== CookiesStorageCallback ==\n已注册 cookies "
                            "回调，环境关闭后会写入 SQLite。");
    return;
  }

  AppendSharedLog(
      "系统",
      Format("== CookiesStorageCallback ==\n注册失败：{}\n", result.message)
          .Utf8(),
      result.response.Utf8(), JsonLogLevel::Warn);
}

void MainFrame::RefreshClientChromeLayout() {
  ApplyContentPreferredSize();
  SyncContentLayoutToClientSize();
}

void MainFrame::SyncContentLayoutToClientSize() {
  Layout();
  if (uiMgr_) {
    const wxSize clientSize = GetClientSize();
    if (clientSize.x <= 0 || clientSize.y <= 0) {
      return;
    }
    uiMgr_->SendSizeEvent();
    // ForceLayout runs DoLayout+Refresh+Update synchronously so controls are
    // positioned and painted before the next event loop cycle.
    uiMgr_->ForceLayout();
  }
}

void MainFrame::ScheduleLayoutRefresh(int delayMs) {
  const int timerId = wxWindow::NewControlId();
  auto *timer = new wxTimer(this, timerId);
  startupLayoutTimers_.push_back(timer);
  timer->StartOnce(delayMs);
}

void MainFrame::OnStartupLayoutTimer(wxTimerEvent &event) {
  const int timerId = event.GetId();
  auto it = std::find_if(startupLayoutTimers_.begin(),
                         startupLayoutTimers_.end(), [timerId](wxTimer *timer) {
                           return timer && timer->GetId() == timerId;
                         });
  if (it == startupLayoutTimers_.end()) {
    event.Skip();
    return;
  }

  wxTimer *timer = *it;
  startupLayoutTimers_.erase(it);
  timer->Stop();
  delete timer;
  SyncContentLayoutToClientSize();
}

void MainFrame::ScheduleStartupLayoutRefreshes() {
  SyncContentLayoutToClientSize();
  CallAfter([this] { SyncContentLayoutToClientSize(); });
#if defined(__WXMAC__) || defined(__APPLE__) || defined(__OSMAC__)
  // Cocoa can finish the startup frame change asynchronously. Retry once so
  // the native status bar and client UI settle against the final client size.
  ScheduleLayoutRefresh(100);
#endif
}

void MainFrame::RequestUiLayoutRefresh() {
  if (!uiMgr_)
    return;
  uiMgr_->RequestLayout();
  uiMgr_->Refresh();
  CallAfter([this] { RefreshClientChromeLayout(); });
}

void MainFrame::BindFrameControls() {
  if (!uiMgr_)
    return;

  auto bindClick = [this](const std::string &name, auto handler) {
    if (auto *ctrl = uiMgr_->FindControl(name)) {
      ctrl->Bind("click", [handler](const wxui::NotifyEvent &) { handler(); });
    }
  };

  bindClick("navBasicFeatures",
            [this] { SelectFeaturePage("tabBasicFeatures"); });
  bindClick("navCapabilityTests",
            [this] { SelectFeaturePage("tabCapabilityTests"); });
  bindClick("navDiagnostics", [this] { SelectFeaturePage("tabDiagnostics"); });
  bindClick("navNewFeatures", [this] { SelectFeaturePage("tabNewFeatures"); });
  bindClick("navDeveloperTools",
            [this] { SelectFeaturePage("tabDeveloperTools"); });
  bindClick("navLanguageZhCN",
            [this] { SetLanguage(Localization::Language::ZhCN); });
  bindClick("navLanguageZhTW",
            [this] { SetLanguage(Localization::Language::ZhTW); });
  bindClick("navLanguageEnUS",
            [this] { SetLanguage(Localization::Language::EnUS); });
  bindClick("navAbout", [this] { OnAbout(); });
  bindClick("navThirdParty", [this] { OnThirdParty(); });
}

void MainFrame::PopulateDiagnosticsTree() {
  if (!diagnosticsTree_)
    return;

  diagnosticsTree_->RemoveAllRoots();

  auto proxy = CreateDiagnosticTreeNode(
      LocalizedCopy("代理诊断", "代理診斷", "Proxy Diagnostics"),
      "diagnosticTabProxy");
  auto environmentOperation = CreateDiagnosticTreeNode(
      LocalizedCopy("环境操作", "環境操作", "Environment Operations"),
      "diagnosticTabEnvCommand");
  auto installBrowser = CreateDiagnosticTreeNode(
      LocalizedCopy("安装浏览器", "安裝瀏覽器", "Install Browser"),
      "diagnosticTabBrowserInstall");

  diagnosticsTree_->AddRoot(proxy);
  diagnosticsTree_->AddRoot(environmentOperation);
  diagnosticsTree_->AddRoot(installBrowser);
  diagnosticsTree_->ExpandAll(true);
  diagnosticsTree_->SelectItem(0, false);
}

void MainFrame::BindDiagnosticsControls() {
  if (!uiMgr_)
    return;

  PopulateDiagnosticsTree();
  PopulateDiagnosticNetworkControls();
  PopulateDiagnosticBrowserInstallControls();
  PopulateDiagnosticEnvironmentDefaults();
  PopulateDiagnosticEnvironmentOperationControls();

  if (diagnosticsTree_) {
    diagnosticsTree_->Bind(
        "itemselect", [this](const wxui::NotifyEvent &event) {
          auto *node = diagnosticsTree_->GetVisibleNode(event.param1);
          if (!node)
            return;

          const std::string tabName = node->GetUserData();
          if (tabName.empty())
            return;

          SelectDiagnosticTab(tabName, node->GetText());
        });
  }

  BindDiagnosticNetworkControls();
  BindDiagnosticEnvironmentControls();
  BindDiagnosticEnvironmentOperationControls();
  BindDiagnosticBrowserInstallControls();

  SelectDiagnosticTab(
      "diagnosticTabProxy",
      LocalizedCopy("代理诊断", "代理診斷", "Proxy Diagnostics"));
}

void MainFrame::SelectDiagnosticTab(const std::string &tabName,
                                    const std::string &title) {
  if (diagnosticsTabs_) {
    diagnosticsTabs_->SelectItem(tabName);
  }
  if (diagnosticTitleLabel_) {
    diagnosticTitleLabel_->SetText(title);
  }
  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText(DiagnosticHintForTab(tabName));
  }
  AppendDiagnosticLog(Format("== 诊断切换 ==\n当前面板：{}\n{}",
                             StringFromUtf8(title),
                             StringFromUtf8(DiagnosticHintForTab(tabName)))
                          .Utf8());
  RequestUiLayoutRefresh();
}

void MainFrame::AppendSharedLog(const std::string &source,
                                const std::string &text,
                                const std::string &rawJson,
                                JsonLogLevel level) {
  AppDatabase::Get().AppendLog(source, text, rawJson, JsonLogLevelToInt(level));
  if (!sharedLog_)
    return;
  sharedLogController_.Append(
      MakeJsonLogEntry(CurrentTimeText(), text, rawJson, source, level));
  RequestUiLayoutRefresh();
}

void MainFrame::AppendDiagnosticLog(const std::string &text,
                                    const std::string &rawJson) {
  AppendSharedLog("诊断", text, rawJson);
}

void MainFrame::AppendSdkLog(const BroSDK::LogEvent &event) {
  const std::string payload = event.data.Utf8();
  if (payload.empty())
    return;

  if (event.type == SDK_LOG_TYPE_SERVER) {
    rapidjson::Document doc;
    if (ParseJsonDocument(payload, doc)) {
      auto appendServerLog = [&](const rapidjson::Value &logObject) {
        const std::string logJson = JsonToString(logObject);
        BroSDK::LogEvent logEvent = event;
        logEvent.data = StringFromUtf8(logJson);
        AppendSharedLog(SdkLogSourceName(event.type), FormatSdkLogText(logEvent),
                        logJson, DetectSdkLogLevel(logEvent));
      };

      if (doc.IsArray()) {
        bool appended = false;
        for (const auto &item : doc.GetArray()) {
          if (!item.IsObject())
            continue;
          appendServerLog(item);
          appended = true;
        }
        if (appended)
          return;
      } else if (doc.IsObject()) {
        appendServerLog(doc);
        return;
      }
    }
  }

  AppendSharedLog(SdkLogSourceName(event.type), FormatSdkLogText(event),
                  payload, DetectSdkLogLevel(event));
}

void MainFrame::PopulateDiagnosticEnvironmentOperationControls() {
  if (!uiMgr_)
    return;
  if (!diagEnvCommandMethodCombo_) {
    diagEnvCommandMethodCombo_ = dynamic_cast<wxui::Combo *>(
        uiMgr_->FindControl("diagEnvCommandMethod"));
  }
  if (diagEnvCommandMethodCombo_) {
    diagEnvCommandMethodCombo_->Clear();
    for (const char *method : {
             "Browser.getVersion",
             "Target.getTargets",
             "Target.attachToTarget",
             "Target.detachFromTarget",
             "Page.enable",
             "Page.navigate",
             "Page.reload",
             "Runtime.enable",
             "Runtime.evaluate",
             "Runtime.callFunctionOn",
             "DOM.getDocument",
             "DOM.querySelector",
             "DOM.getBoxModel",
             "Input.dispatchMouseEvent",
             "Input.dispatchKeyEvent",
             "Input.insertText",
             "Emulation.setDeviceMetricsOverride",
             "Emulation.clearDeviceMetricsOverride",
             "Network.enable",
             "Network.getCookies",
             "Network.setCookie",
             "Network.setCookies",
             "Storage.getCookies",
             "Storage.setCookies",
         }) {
      diagEnvCommandMethodCombo_->AddItem(std::string_view(method));
    }
    diagEnvCommandMethodCombo_->SetSelection(0);
  }
  if (diagEnvCommandParamsEditor_ &&
      TrimUtf8(diagEnvCommandParamsEditor_->GetValueUtf8()).empty()) {
    diagEnvCommandParamsEditor_->SetValue(std::string_view("{}"));
  }
  UpdateDiagnosticEnvironmentOperationJson();
}

void MainFrame::BindDiagnosticEnvironmentOperationControls() {
  if (!uiMgr_)
    return;

  diagnosticEnvironmentOperationButtons_.clear();
  for (const char *name : {"btnDiagEnvCommandRefreshJson",
                           "btnDiagEnvCommandExecute"}) {
    if (auto *button = uiMgr_->FindControl(name)) {
      diagnosticEnvironmentOperationButtons_.push_back(button);
    }
  }

  auto bindValueChanged = [this](const std::string &name) {
    if (auto *control = uiMgr_->FindControl(name)) {
      control->Bind("valuechanged", [this](const wxui::NotifyEvent &) {
        UpdateDiagnosticEnvironmentOperationJson();
      });
    }
  };
  bindValueChanged("diagEnvCommandId");
  if (diagEnvCommandMethodCombo_) {
    diagEnvCommandMethodCombo_->Bind(
        "select", [this](const wxui::NotifyEvent &) {
          UpdateDiagnosticEnvironmentOperationJson();
        });
  }
  bindValueChanged("diagEnvCommandSessionId");
  if (diagEnvCommandParamsEditor_) {
    diagEnvCommandParamsEditor_->Bind(
        "valuechanged", [this](const wxui::NotifyEvent &) {
          UpdateDiagnosticEnvironmentOperationJson();
        });
  }
  if (auto *refresh = uiMgr_->FindControl("btnDiagEnvCommandRefreshJson")) {
    refresh->Bind("click", [this](const wxui::NotifyEvent &) {
      UpdateDiagnosticEnvironmentOperationJson();
    });
  }
  if (auto *execute = uiMgr_->FindControl("btnDiagEnvCommandExecute")) {
    execute->Bind("click", [this](const wxui::NotifyEvent &) {
      RunDiagnosticEnvironmentOperationAction();
    });
  }
}

std::string
MainFrame::BuildDiagnosticEnvironmentOperationRequestJsonFromControls() const {
  if (!uiMgr_) {
    return BuildBrowserCommandRequestJson("", "Browser.getVersion", "", "{}");
  }
  const std::string envId =
      TrimUtf8(GetEditValueUtf8(uiMgr_, "diagEnvCommandId"));
  const std::string method =
      TrimUtf8(GetComboValueUtf8(uiMgr_, "diagEnvCommandMethod"));
  const std::string sessionId =
      TrimUtf8(GetEditValueUtf8(uiMgr_, "diagEnvCommandSessionId"));
  const std::string params =
      diagEnvCommandParamsEditor_ ? diagEnvCommandParamsEditor_->GetValueUtf8()
                                  : "{}";
  return BuildBrowserCommandRequestJson(
      envId, method.empty() ? "Browser.getVersion" : method, sessionId, params);
}

void MainFrame::UpdateDiagnosticEnvironmentOperationJson() {
  if (!diagEnvCommandRequestEditor_)
    return;
  diagEnvCommandRequestEditor_->SetValue(std::string_view(
      BuildDiagnosticEnvironmentOperationRequestJsonFromControls()));
}

bool MainFrame::BuildDiagnosticEnvironmentOperationRequest(
    std::string *request, std::string *errorMessage) const {
  if (!request)
    return false;
  if (!BroSDK::Get().IsInitialized()) {
    if (errorMessage)
      *errorMessage = "SDK 尚未初始化，无法发送 CDP 指令。";
    return false;
  }
  const std::string envId =
      TrimUtf8(GetEditValueUtf8(uiMgr_, "diagEnvCommandId"));
  if (!IsSafeEnvId(envId)) {
    if (errorMessage)
      *errorMessage = "请输入有效的环境 ID。";
    return false;
  }
  const std::string method =
      TrimUtf8(GetComboValueUtf8(uiMgr_, "diagEnvCommandMethod"));
  if (!IsValidCdpMethodName(method)) {
    if (errorMessage)
      *errorMessage = "CDP method 必须是类似 Browser.getVersion 的有界方法名。";
    return false;
  }
  const std::string sessionId =
      TrimUtf8(GetEditValueUtf8(uiMgr_, "diagEnvCommandSessionId"));
  if (!IsValidCdpSessionId(sessionId)) {
    if (errorMessage)
      *errorMessage = "sessionId 格式无效或长度超过 256。";
    return false;
  }
  const std::string params =
      diagEnvCommandParamsEditor_ ? diagEnvCommandParamsEditor_->GetValueUtf8()
                                  : "{}";
  if (TrimUtf8(params).size() > kMaxRawJsonBytes) {
    if (errorMessage)
      *errorMessage = "CDP params JSON 过大，请控制在 256KB 以内。";
    return false;
  }
  rapidjson::Document paramsDoc;
  if (!ParseJsonDocument(TrimUtf8(params).empty() ? "{}" : params, paramsDoc) ||
      !paramsDoc.IsObject()) {
    if (errorMessage)
      *errorMessage = "CDP params 必须是 JSON 对象。";
    return false;
  }

  *request = BuildBrowserCommandRequestJson(envId, method, sessionId, params);
  return ValidateJsonPayload(*request, errorMessage);
}

void MainFrame::SetDiagnosticEnvironmentOperationBusy(bool busy) {
  diagnosticEnvironmentOperationRunning_ = busy;
  for (auto *button : diagnosticEnvironmentOperationButtons_) {
    if (button)
      button->SetEnabled(!busy);
  }
}

void MainFrame::RunDiagnosticEnvironmentOperationAction() {
  if (diagnosticEnvironmentOperationRunning_)
    return;

  std::string request;
  std::string errorMessage;
  if (!BuildDiagnosticEnvironmentOperationRequest(&request, &errorMessage)) {
    if (diagnosticStatusLabel_)
      diagnosticStatusLabel_->SetText(errorMessage);
    if (diagEnvCommandResultEditor_)
      diagEnvCommandResultEditor_->SetValue(std::string_view(errorMessage));
    AppendDiagnosticLog(Format("== CDP 指令参数失败 ==\n{}\n",
                               StringFromUtf8(errorMessage))
                            .Utf8());
    RequestUiLayoutRefresh();
    return;
  }

  SetDiagnosticEnvironmentOperationBusy(true);
  UpdateDiagnosticEnvironmentOperationJson();
  if (diagnosticStatusLabel_)
    diagnosticStatusLabel_->SetText("CDP 指令正在执行...");
  if (diagEnvCommandResultEditor_)
    diagEnvCommandResultEditor_->SetValue(std::string_view("执行中..."));
  AppendDiagnosticLog(
      Format("== BrowserCommand 请求 ==\n{}", StringFromUtf8(request)).Utf8(),
      request);
  PersistRuntimeRequest("diagnostic", "diag-env-command",
                        "Environment / BrowserCommand", request);

  auto asyncUiEnabled = asyncUiEnabled_;
  std::thread([this, asyncUiEnabled, request] {
    BroSDK::Result result;
    const bool called = BroSDK::Get().BrowserCommand(request, &result);
    if (!called && result.message.empty()) {
      result.ok = false;
      result.message = "BroSDK BrowserCommand 调用失败。";
    }
    CallAfterIfAlive(asyncUiEnabled, [this, request, result] {
      OnDiagnosticEnvironmentOperationResult(request, result);
    });
  }).detach();
}

void MainFrame::OnDiagnosticEnvironmentOperationResult(
    const std::string &request, const BroSDK::Result &result) {
  SetDiagnosticEnvironmentOperationBusy(false);
  const std::string response = result.response.Utf8();
  const std::string displayResponse =
      response.empty() ? result.message.Utf8() : PrettyJsonOrRaw(response);

  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText(result.ok ? "CDP 指令执行完成。"
                                              : "CDP 指令执行失败。");
  }
  if (diagEnvCommandResultEditor_) {
    diagEnvCommandResultEditor_->SetValue(std::string_view(
        Format("code: {}\nok: {}\nmessage: {}\n\n{}",
               result.code, result.ok ? "true" : "false", result.message,
               StringFromUtf8(displayResponse.empty() ? "-" : displayResponse))
            .Utf8()));
  }
  AppendDiagnosticLog(
      Format("== BrowserCommand 结果 ==\ncode: {}\nok: {}\nmessage: {}\n"
             "request:\n{}\nresponse:\n{}\n",
             result.code, result.ok ? "true" : "false", result.message,
             StringFromUtf8(request),
             StringFromUtf8(displayResponse.empty() ? "-" : displayResponse))
          .Utf8(),
      response);
  PersistRuntimeResult("diagnostic", "diag-env-command",
                       "Environment / BrowserCommand", request, result);
  RequestUiLayoutRefresh();
}

void MainFrame::PopulateDiagnosticNetworkControls() {
  if (!uiMgr_)
    return;
  SetEditValueUtf8(uiMgr_, "diagNetDiagProxy", "");
  SetEditValueUtf8(uiMgr_, "diagNetDiagBridgeProxy", "");
  SetEditValueUtf8(uiMgr_, "diagNetDiagUrl", "https://myip.ipipv.com");
  UpdateDiagnosticNetworkJson();
}

void MainFrame::BindDiagnosticNetworkControls() {
  if (!uiMgr_)
    return;

  auto bindValueChanged = [this](const std::string &name) {
    if (auto *ctrl = uiMgr_->FindControl(name)) {
      ctrl->Bind("valuechanged", [this](const wxui::NotifyEvent &) {
        UpdateDiagnosticNetworkJson();
      });
    }
  };

  bindValueChanged("diagNetDiagProxy");
  bindValueChanged("diagNetDiagBridgeProxy");
  bindValueChanged("diagNetDiagUrl");

  diagnosticNetworkActionButtons_.clear();
  for (const char *name : {"btnDiagSystemProxy", "btnDiagNetDiag"}) {
    if (auto *button = uiMgr_->FindControl(name)) {
      diagnosticNetworkActionButtons_.push_back(button);
    }
  }

  if (auto *run = uiMgr_->FindControl("btnDiagSystemProxy")) {
    run->Bind("click", [this](const wxui::NotifyEvent &) {
      RunDiagnosticSystemProxyAction();
    });
  }

  if (auto *run = uiMgr_->FindControl("btnDiagNetDiag")) {
    run->Bind("click", [this](const wxui::NotifyEvent &) {
      RunDiagnosticNetworkAction();
    });
  }
}

std::string MainFrame::BuildDiagnosticNetworkRequestJsonFromControls() const {
  if (!uiMgr_)
    return BuildNetworkDiagnosticsRequestJson();
  return BuildNetworkDiagnosticsRequestJson(
      TrimUtf8(GetEditValueUtf8(uiMgr_, "diagNetDiagProxy")),
      TrimUtf8(GetEditValueUtf8(uiMgr_, "diagNetDiagBridgeProxy")),
      TrimUtf8(GetEditValueUtf8(uiMgr_, "diagNetDiagUrl")));
}

void MainFrame::UpdateDiagnosticNetworkJson() {
  if (!uiMgr_)
    return;
  if (diagnosticNetworkActionRunning_)
    return;
  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText(
        std::string("参数已更新，等待点击“开始检测”。"));
  }
  SetDiagnosticNetworkProgress(
      0, "参数已更新，点击“开始检测”后执行 NetworkDiagnostics。",
      BuildNetworkDiagnosticPlanTrace(
          BuildDiagnosticNetworkRequestJsonFromControls()));
}

void MainFrame::SetDiagnosticNetworkProgress(int percent,
                                             const std::string &status,
                                             const std::string &trace,
                                             bool failed) {
  const int clamped = std::clamp(percent, 0, 100);
  if (diagNetDiagProgress_) {
    diagNetDiagProgress_->SetAttribute("textcolor",
                                       failed ? "#FFEF4444" : "#FF22C55E");
    diagNetDiagProgress_->SetValue(clamped);
  }
  if (diagNetDiagProgressPercentLabel_) {
    diagNetDiagProgressPercentLabel_->SetAttribute(
        "textcolor", failed ? "#FFFF6B6B" : "#FFE7ECEF");
    diagNetDiagProgressPercentLabel_->SetText(Format("{}%", clamped).Utf8());
  }
  if (diagNetDiagProgressLabel_) {
    diagNetDiagProgressLabel_->SetAttribute("textcolor",
                                            failed ? "#FFFF6B6B" : "#FFB8C2CC");
    diagNetDiagProgressLabel_->SetText(status);
  }
  SetDiagnosticNetworkTrace(trace, failed);
  RequestUiLayoutRefresh();
}

void MainFrame::SetDiagnosticNetworkTrace(const std::string &trace,
                                          bool failed) {
  (void)failed;
  if (!diagNetDiagTrace_)
    return;

  diagNetDiagTrace_->Clear();
  std::size_t pos = 0;
  while (pos < trace.size()) {
    const std::size_t next = trace.find('\n', pos);
    const std::size_t end = next == std::string::npos ? trace.size() : next + 1;
    const std::string line = trace.substr(pos, end - pos);
    const std::string lower = ToLowerAscii(line);
    wxColour color(232, 232, 232);
    if (line.find("[ERROR]") != std::string::npos ||
        line.find("失败") != std::string::npos ||
        line.find("错误") != std::string::npos ||
        line.find("未通过") != std::string::npos ||
        lower.find("failed") != std::string::npos) {
      color = wxColour(255, 107, 107);
    } else if (line.find("[WARN]") != std::string::npos ||
               line.find("警告") != std::string::npos ||
               lower.find("warning") != std::string::npos) {
      color = wxColour(251, 191, 36);
    } else if (line.find("[OK]") != std::string::npos) {
      color = wxColour(34, 197, 94);
    }
    diagNetDiagTrace_->AppendText(std::string_view(line), color);
    if (next == std::string::npos)
      break;
    pos = end;
  }
}

void MainFrame::SetDiagnosticNetworkBusy(bool busy) {
  diagnosticNetworkActionRunning_ = busy;
  for (auto *button : diagnosticNetworkActionButtons_) {
    if (button)
      button->SetEnabled(!busy && !diagnosticSystemProxyActionRunning_);
  }
  RequestUiLayoutRefresh();
}

void MainFrame::RunDiagnosticSystemProxyAction() {
  if (diagnosticNetworkActionRunning_ || diagnosticSystemProxyActionRunning_) {
    AppendDiagnosticLog("== 系统代理检测 ==\n已有代理诊断正在执行，请稍候。");
    return;
  }

  diagnosticSystemProxyActionRunning_ = true;
  SetDiagnosticNetworkBusy(false);
  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText("SystemProxyDiagnostics 正在执行...");
  }
  SetDiagnosticNetworkProgress(
      8, "正在读取当前系统代理。",
      "[08%] 调用 BroSDK SystemProxyDiagnostics，读取系统代理配置。\n");
  AppendDiagnosticLog(
      "== SystemProxyDiagnostics ==\n正在读取当前系统代理，并转换为 "
      "libuvbrg 可用 upstream route。");

  auto asyncUiEnabled = asyncUiEnabled_;
  std::thread([this, asyncUiEnabled] {
    const auto started = std::chrono::steady_clock::now();
    BroSDK::Result result;
    const bool called = BroSDK::Get().SystemProxyDiagnostics(&result);
    const auto finished = std::chrono::steady_clock::now();
    const auto elapsedMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(finished -
                                                              started)
            .count();
    if (!called && result.message.empty()) {
      result.ok = false;
      result.message = "BroSDK 系统代理检测调用失败。";
    }
    CallAfterIfAlive(asyncUiEnabled, [this, result, elapsedMs] {
      OnDiagnosticSystemProxyResult(result, elapsedMs);
    });
  }).detach();
}

void MainFrame::RunDiagnosticNetworkAction() {
  if (diagnosticNetworkActionRunning_) {
    AppendDiagnosticLog("== 网络检测 ==\n已有网络检测正在执行，请稍候。");
    return;
  }

  const std::string request = BuildDiagnosticNetworkRequestJsonFromControls();
  std::string errorMessage;
  if (!ValidateJsonPayload(request, &errorMessage)) {
    if (diagnosticStatusLabel_)
      diagnosticStatusLabel_->SetText(errorMessage);
    SetDiagnosticNetworkProgress(0, errorMessage,
                                 BuildNetworkDiagnosticPlanTrace(request) +
                                     "\n[ERROR] " + errorMessage + "\n",
                                 true);
    AppendDiagnosticLog(
        Format("== 网络检测参数校验失败 ==\n{}\n", StringFromUtf8(errorMessage))
            .Utf8());
    RequestUiLayoutRefresh();
    return;
  }

  const std::string url = TrimUtf8(GetEditValueUtf8(uiMgr_, "diagNetDiagUrl"));
  if (url.empty() || !IsAllowedValidationUrl(url)) {
    errorMessage = "URL 只支持 http:// 或 https://，且长度不能超过 2048。";
    if (diagnosticStatusLabel_)
      diagnosticStatusLabel_->SetText(errorMessage);
    SetDiagnosticNetworkProgress(0, errorMessage,
                                 BuildNetworkDiagnosticPlanTrace(request) +
                                     "\n[ERROR] " + errorMessage + "\n",
                                 true);
    AppendDiagnosticLog(
        Format("== 网络检测参数校验失败 ==\n{}\n", StringFromUtf8(errorMessage))
            .Utf8());
    RequestUiLayoutRefresh();
    return;
  }

  const std::string proxy =
      TrimUtf8(GetEditValueUtf8(uiMgr_, "diagNetDiagProxy"));
  const std::string bridgeProxy =
      TrimUtf8(GetEditValueUtf8(uiMgr_, "diagNetDiagBridgeProxy"));
  if (!IsAllowedDiagnosticProxyUrl(proxy)) {
    errorMessage = "代理地址需使用 socks5://、socks5h://、http:// 或 "
                   "https://，长度不超过 2048。";
    if (diagnosticStatusLabel_)
      diagnosticStatusLabel_->SetText(errorMessage);
    SetDiagnosticNetworkProgress(0, errorMessage,
                                 BuildNetworkDiagnosticPlanTrace(request) +
                                     "\n[ERROR] " + errorMessage + "\n",
                                 true);
    AppendDiagnosticLog(
        Format("== 网络检测参数校验失败 ==\n{}\n", StringFromUtf8(errorMessage))
            .Utf8());
    RequestUiLayoutRefresh();
    return;
  }
  if (!IsAllowedDiagnosticProxyUrl(bridgeProxy)) {
    errorMessage = "代理桥地址需使用 socks5://、socks5h://、http:// 或 "
                   "https://，长度不超过 2048。";
    if (diagnosticStatusLabel_)
      diagnosticStatusLabel_->SetText(errorMessage);
    SetDiagnosticNetworkProgress(0, errorMessage,
                                 BuildNetworkDiagnosticPlanTrace(request) +
                                     "\n[ERROR] " + errorMessage + "\n",
                                 true);
    AppendDiagnosticLog(
        Format("== 网络检测参数校验失败 ==\n{}\n", StringFromUtf8(errorMessage))
            .Utf8());
    RequestUiLayoutRefresh();
    return;
  }

  SetDiagnosticNetworkBusy(true);
  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText(
        std::string("NetworkDiagnostics 正在执行..."));
  }
  SetDiagnosticNetworkProgress(2, "准备执行 NetworkDiagnostics。",
                               BuildNetworkDiagnosticPlanTrace(request));
  AppendDiagnosticLog(
      "== NetworkDiagnostics "
      "==\n已从左侧控件生成诊断请求，右侧开始输出分阶段代理链路明细。");

  PersistRuntimeRequest("diagnostic", "network-diagnostics",
                        "Network / NetworkDiagnostics", request);

  auto asyncUiEnabled = asyncUiEnabled_;
  std::thread([this, asyncUiEnabled, request] {
    std::string trace = BuildNetworkDiagnosticPlanTrace(request);
    auto postProgress = [this, asyncUiEnabled](int percent, std::string status,
                                               std::string snapshot) {
      CallAfterIfAlive(asyncUiEnabled,
                       [this, percent, status = std::move(status),
                        snapshot = std::move(snapshot)] {
        SetDiagnosticNetworkProgress(percent, status, snapshot);
      });
    };
    auto stage = [&](int percent, const std::string &status) {
      trace += Format("\n[{}%] {}\n", percent, StringFromUtf8(status)).Utf8();
      postProgress(percent, status, trace);
      std::this_thread::sleep_for(std::chrono::milliseconds(80));
    };

    stage(8, "参数语法校验完成，代理凭据已脱敏进入显示层。");
    stage(18, "代理链路已建模：目标代理、前置代理桥与 URL Probe 已准备。");
    stage(32, "调用 BroSDK NetworkDiagnostics，等待 SDK 内部 "
              "DNS/TCP/代理握手/URL Probe 明细。");

    const auto started = std::chrono::steady_clock::now();
    BroSDK::Result result;
    const bool called = BroSDK::Get().NetworkDiagnostics(request, &result);
    const auto finished = std::chrono::steady_clock::now();
    const auto elapsedMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(finished -
                                                              started)
            .count();
    if (!called && result.message.empty()) {
      result.ok = false;
      result.message = "BroSDK 网络检测调用失败。";
    }
    trace += "\n[72%] SDK 调用返回，开始解析诊断体与事件明细。\n";
    postProgress(72, "SDK 已返回，正在解析诊断体。", trace);
    CallAfterIfAlive(asyncUiEnabled,
                     [this, request, result, elapsedMs, trace] {
      OnDiagnosticNetworkResult(request, result, elapsedMs, trace);
    });
  }).detach();
}

void MainFrame::OnDiagnosticNetworkResult(const std::string &request,
                                          const BroSDK::Result &result,
                                          long long elapsedMs,
                                          const std::string &progressTrace) {
  PersistRuntimeResult("diagnostic", "network-diagnostics",
                       "Network / NetworkDiagnostics", request, result);
  SetDiagnosticNetworkBusy(false);

  const std::string response = result.response.Utf8();
  const NetworkDiagnosticReport report = BuildNetworkDiagnosticResponseReport(
      progressTrace, response, result.ok, result.code, result.message.Utf8(),
      elapsedMs);
  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText(report.status);
  }
  SetDiagnosticNetworkProgress(report.progress, report.status, report.text,
                               !report.passed);
  const std::string messageSummary =
      CompactDiagnosticMessage(result.message.Utf8());
  AppendDiagnosticLog(
      Format("== NetworkDiagnostics 结果 ==\ncode: {}\nsdkCallOk: {}\npassed: "
             "{}\nprogress: {}%\nmessage: {}\nelapsed: {} ms\nrequest: "
             "已隐藏原始 JSON，右侧显示结构化明细。\n",
             result.code, result.ok ? "true" : "false",
             report.passed ? "true" : "false", report.progress,
             StringFromUtf8(messageSummary), elapsedMs)
          .Utf8());
  if (report.passed) {
    SaveSuccessfulParameters("network-diagnostics");
  }
  RequestUiLayoutRefresh();
}

void MainFrame::OnDiagnosticSystemProxyResult(const BroSDK::Result &result,
                                              long long elapsedMs) {
  diagnosticSystemProxyActionRunning_ = false;
  SetDiagnosticNetworkBusy(false);

  const std::string response = result.response.Utf8();
  bool passed = false;
  const std::string report = BuildSystemProxyDiagnosticReport(
      response, result.ok, result.code, result.message.Utf8(), elapsedMs,
      &passed);
  const std::string status =
      passed ? "系统代理可作为 bridge upstream。"
             : "系统代理检测完成，请查看右侧结论。";
  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText(status);
  }
  SetDiagnosticNetworkProgress(100, status, report, false);
  AppendDiagnosticLog(
      Format("== SystemProxyDiagnostics 结果 ==\ncode: {}\nok: {}\n"
             "bridgeSupported: {}\nelapsed: {} ms\nresponse:\n{}\n",
             result.code, result.ok ? "true" : "false",
             passed ? "true" : "false", elapsedMs,
             StringFromUtf8(response.empty() ? "-" : PrettyJsonOrRaw(response)))
          .Utf8(),
      response);
  RequestUiLayoutRefresh();
}

void MainFrame::PopulateDiagnosticBrowserInstallControls() {
  wxui::UIManager *mgr =
      browserInstallDialogMgr_ ? browserInstallDialogMgr_ : uiMgr_;
  if (!mgr)
    return;
  diagBrowserInstallCoreList_ = dynamic_cast<wxui::List *>(
      mgr->FindControl("diagBrowserInstallCoreList"));
  diagBrowserInstallProgress_ = dynamic_cast<wxui::Progress *>(
      mgr->FindControl("diagBrowserInstallProgress"));
  diagBrowserInstallProgressPercentLabel_ =
      mgr->FindControl("diagBrowserInstallProgressPercent");
  diagBrowserInstallProgressLabel_ =
      mgr->FindControl("diagBrowserInstallProgressLabel");

  diagnosticBrowserInstallAvailableCores_ =
      BroSDK::Get().GetSupportedBrowserCores();
  const auto installedCores = BroSDK::Get().GetInstalledBrowserCores();
  if (!diagnosticBrowserInstallActionRunning_) {
    diagnosticBrowserInstallInstalledCores_ = installedCores;
  } else {
    for (const auto &installedCore : installedCores) {
      const std::string installedKey = BrowserInstallCoreKey(installedCore);
      auto installedIt = std::find_if(
          diagnosticBrowserInstallInstalledCores_.begin(),
          diagnosticBrowserInstallInstalledCores_.end(),
          [&](const BroSDK::InitResponse::BrowserCore &existing) {
            return BrowserInstallCoreKey(existing) == installedKey;
          });
      if (installedIt == diagnosticBrowserInstallInstalledCores_.end()) {
        diagnosticBrowserInstallInstalledCores_.push_back(installedCore);
      } else if (!BrowserInstallCoreMd5(installedCore).empty()) {
        installedIt->md5 = installedCore.md5;
      }
    }
  }
  if (diagnosticBrowserInstallAvailableCores_.empty()) {
    for (int major : BroSDK::Get().GetSupportedBrowserMajors()) {
      BroSDK::InitResponse::BrowserCore core;
      core.type = "chrome";
      core.major = major;
      diagnosticBrowserInstallAvailableCores_.push_back(std::move(core));
    }
  }
  std::stable_sort(
      diagnosticBrowserInstallAvailableCores_.begin(),
      diagnosticBrowserInstallAvailableCores_.end(),
      [this](const BroSDK::InitResponse::BrowserCore &left,
             const BroSDK::InitResponse::BrowserCore &right) {
        const bool leftInstalled =
            IsDiagnosticBrowserInstallCoreInstalled(left);
        const bool rightInstalled =
            IsDiagnosticBrowserInstallCoreInstalled(right);
        return leftInstalled && !rightInstalled;
      });

  if (diagBrowserInstallCoreList_) {
    diagBrowserInstallCoreList_->ClearItems();
    int index = 0;
    for (const auto &core : diagnosticBrowserInstallAvailableCores_) {
      if (core.major <= 0) {
        continue;
      }
      const bool installed = IsDiagnosticBrowserInstallCoreInstalled(core);
      auto row = std::make_shared<wxui::ListContainerElement>();
      auto option = std::make_shared<wxui::Option>();
      option->SetAttribute("name", "diagBrowserInstallCore" +
                                       std::to_string(index));
      option->SetAttribute("height", "34");
      option->SetAttribute("optionstyle", "checkbox");
      option->SetAttribute("selected", "false");
      option->SetAttribute("cancelselected", installed ? "false" : "true");
      option->SetAttribute("textpadding", "6,0,8,0");
      option->SetAttribute("textcolor",
                           installed ? "#FF9CA3AF" : "#FFE7ECEF");
      option->SetAttribute("disabledtextcolor", "#FF8C96A3");
      option->SetAttribute("selectedtextcolor",
                           installed ? "#FFB8C2CC" : "#FFFFFFFF");
      option->SetAttribute("selectedbkcolor",
                           installed ? "#FF3A3A3A" : "#FF9A3412");
      option->SetAttribute("bordercolor",
                           installed ? "#FF4B5563" : "#FF64748B");
      option->SetText(installed ? BrowserInstallCoreLabel(core) + "  [已安装]"
                                : BrowserInstallCoreLabel(core));
      option->SetEnabled(!installed);
      if (!installed) {
        option->Bind("click", [this](const wxui::NotifyEvent &) {
          UpdateDiagnosticBrowserInstallSelection();
        });
      }
      row->Add(std::move(option));
      row->SetEnabled(!installed);
      diagBrowserInstallCoreList_->AppendContainerItem(std::move(row), 36);
      ++index;
    }
  }

  UpdateDiagnosticBrowserInstallSelection();
  SetDiagnosticBrowserInstallBusy(diagnosticBrowserInstallActionRunning_);
}

void MainFrame::SyncDiagnosticBrowserInstallInstalledCores() {
  if (!BroSDK::Get().IsInitialized()) {
    return;
  }
  BroSDK::Result infoResult;
  if (!BroSDK::Get().Info(&infoResult) || !infoResult.ok) {
    AppendDiagnosticLog(
        Format("== SDKInfo 同步本地内核失败 ==\n{}\n", infoResult.message)
            .Utf8());
  }
}

void MainFrame::RefreshDiagnosticBrowserInstallInstalledCores() {
  if (diagnosticBrowserInstallRefreshRunning_) {
    AppendDiagnosticLog(
        "== BrowserInstall 刷新 ==\n本地浏览器列表正在刷新，请稍候。");
    return;
  }
  if (diagnosticBrowserInstallActionRunning_) {
    const std::string message =
        "浏览器安装任务进行中，请等待完成后再刷新本地安装状态。";
    if (diagnosticStatusLabel_) {
      diagnosticStatusLabel_->SetText(message);
    }
    SetDiagnosticBrowserInstallProgress(0, message, true);
    AppendDiagnosticLog("== BrowserInstall 刷新 ==\n" + message);
    return;
  }
  if (!BroSDK::Get().IsInitialized()) {
    const std::string message = "SDK 尚未初始化，无法调用 sdk_info 刷新。";
    if (diagnosticStatusLabel_) {
      diagnosticStatusLabel_->SetText(message);
    }
    SetDiagnosticBrowserInstallProgress(0, message, true);
    AppendDiagnosticLog("== BrowserInstall 刷新 ==\n" + message);
    return;
  }

  SetDiagnosticBrowserInstallRefreshBusy(true);
  SetDiagnosticBrowserInstallProgress(
      5, "正在通过 sdk_info 刷新本地已安装浏览器列表...");
  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText(
        "正在通过 sdk_info 刷新本地已安装浏览器列表...");
  }
  AppendDiagnosticLog(
      "== BrowserInstall 刷新 ==\n正在调用 sdk_info 获取本地已安装浏览器列表。");

  auto asyncUiEnabled = asyncUiEnabled_;
  std::thread([this, asyncUiEnabled] {
    BroSDK::Result result;
    const bool called = BroSDK::Get().Info(&result);
    if (!called && result.message.empty()) {
      result.ok = false;
      result.message = "sdk_info 调用失败。";
    }
    CallAfterIfAlive(asyncUiEnabled,
        [this, result] { OnDiagnosticBrowserInstallRefreshResult(result); });
  }).detach();
}

void MainFrame::OnDiagnosticBrowserInstallRefreshResult(
    const BroSDK::Result &result) {
  SetDiagnosticBrowserInstallRefreshBusy(false);

  const std::string response = result.response.Utf8();
  const std::string displayResponse =
      response.empty() ? result.message.Utf8() : response;
  if (!result.ok) {
    const std::string message =
        result.message.Utf8().empty() ? "sdk_info 刷新失败。"
                                      : result.message.Utf8();
    if (diagnosticStatusLabel_) {
      diagnosticStatusLabel_->SetText(message);
    }
    SetDiagnosticBrowserInstallProgress(0, message, true);
    AppendDiagnosticLog(
        Format("== BrowserInstall 刷新结果 ==\ncode: {}\nok: false\nmessage: "
               "{}\nresponse:\n{}\n",
               result.code, result.message,
               StringFromUtf8(displayResponse.empty() ? "-" : displayResponse))
            .Utf8(),
        response);
    return;
  }

  PopulateDiagnosticBrowserInstallControls();
  const auto installedCores = BroSDK::Get().GetInstalledBrowserCores();
  const std::string message =
      Format("已通过 sdk_info 刷新，本地已安装 {} 个浏览器内核。",
             static_cast<int>(installedCores.size()))
          .Utf8();
  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText(message);
  }
  SetDiagnosticBrowserInstallProgress(100, message);
  AppendDiagnosticLog(
      Format("== BrowserInstall 刷新结果 ==\ncode: {}\nok: true\n本地已安装内核: "
             "{}\nresponse:\n{}\n",
             result.code, static_cast<int>(installedCores.size()),
             StringFromUtf8(displayResponse.empty() ? "-" : displayResponse))
          .Utf8(),
      response);
  RequestUiLayoutRefresh();
}

void MainFrame::RefreshBrowserInstallCacheCleanupInstalledCores() {
  if (browserInstallCacheCleanupRefreshRunning_) {
    AppendDiagnosticLog(
        "== BrowserCacheCleanup 刷新 ==\n本地浏览器列表正在刷新，请稍候。");
    return;
  }
  if (browserInstallCacheCleanupActionRunning_) {
    const std::string message =
        "安装缓存清理正在执行，请等待完成后再刷新本地安装状态。";
    if (browserInstallCacheCleanupStatusLabel_) {
      browserInstallCacheCleanupStatusLabel_->SetText(message);
    }
    if (diagnosticStatusLabel_) {
      diagnosticStatusLabel_->SetText(message);
    }
    AppendDiagnosticLog("== BrowserCacheCleanup 刷新 ==\n" + message);
    RequestUiLayoutRefresh();
    return;
  }
  if (!BroSDK::Get().IsInitialized()) {
    const std::string message = "SDK 尚未初始化，无法调用 sdk_info 刷新。";
    if (browserInstallCacheCleanupStatusLabel_) {
      browserInstallCacheCleanupStatusLabel_->SetText(message);
    }
    if (diagnosticStatusLabel_) {
      diagnosticStatusLabel_->SetText(message);
    }
    AppendDiagnosticLog("== BrowserCacheCleanup 刷新 ==\n" + message);
    RequestUiLayoutRefresh();
    return;
  }

  SetBrowserInstallCacheCleanupRefreshBusy(true);
  const std::string message =
      "正在通过 sdk_info 刷新本地已安装浏览器列表...";
  if (browserInstallCacheCleanupStatusLabel_) {
    browserInstallCacheCleanupStatusLabel_->SetText(message);
  }
  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText(message);
  }
  AppendDiagnosticLog(
      "== BrowserCacheCleanup 刷新 ==\n正在调用 sdk_info 获取本地已安装浏览器列表。");

  auto asyncUiEnabled = asyncUiEnabled_;
  std::thread([this, asyncUiEnabled] {
    BroSDK::Result result;
    const bool called = BroSDK::Get().Info(&result);
    if (!called && result.message.empty()) {
      result.ok = false;
      result.message = "sdk_info 调用失败。";
    }
    CallAfterIfAlive(asyncUiEnabled, [this, result] {
      OnBrowserInstallCacheCleanupRefreshResult(result);
    });
  }).detach();
}

void MainFrame::OnBrowserInstallCacheCleanupRefreshResult(
    const BroSDK::Result &result) {
  SetBrowserInstallCacheCleanupRefreshBusy(false);

  const std::string response = result.response.Utf8();
  const std::string displayResponse =
      response.empty() ? result.message.Utf8() : response;
  if (!result.ok) {
    const std::string message =
        result.message.Utf8().empty() ? "sdk_info 刷新失败。"
                                      : result.message.Utf8();
    if (browserInstallCacheCleanupStatusLabel_) {
      browserInstallCacheCleanupStatusLabel_->SetText(message);
    }
    if (diagnosticStatusLabel_) {
      diagnosticStatusLabel_->SetText(message);
    }
    AppendDiagnosticLog(
        Format("== BrowserCacheCleanup 刷新结果 ==\ncode: {}\nok: false\n"
               "message: {}\nresponse:\n{}\n",
               result.code, result.message,
               StringFromUtf8(displayResponse.empty() ? "-" : displayResponse))
            .Utf8(),
        response);
    RequestUiLayoutRefresh();
    return;
  }

  PopulateBrowserInstallCacheCleanupControls();
  const auto installedCores = GetSortedInstalledBrowserInstallCores();
  const std::string message =
      Format("已通过 sdk_info 刷新，本地已安装 {} 个浏览器内核。",
             static_cast<int>(installedCores.size()))
          .Utf8();
  if (browserInstallCacheCleanupStatusLabel_) {
    browserInstallCacheCleanupStatusLabel_->SetText(message);
  }
  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText(message);
  }
  AppendDiagnosticLog(
      Format("== BrowserCacheCleanup 刷新结果 ==\ncode: {}\nok: true\n"
             "本地已安装内核: {}\nresponse:\n{}\n",
             result.code, static_cast<int>(installedCores.size()),
             StringFromUtf8(displayResponse.empty() ? "-" : displayResponse))
          .Utf8(),
      response);
  RequestUiLayoutRefresh();
}

void MainFrame::BindDiagnosticBrowserInstallControls() {
  wxui::UIManager *mgr =
      browserInstallDialogMgr_ ? browserInstallDialogMgr_ : uiMgr_;
  if (!mgr)
    return;

  diagnosticBrowserInstallActionButtons_.clear();
  diagnosticBrowserInstallRefreshButtons_.clear();
  if (auto *button = mgr->FindControl("btnDiagBrowserInstall")) {
    diagnosticBrowserInstallActionButtons_.push_back(button);
    button->Bind("click", [this](const wxui::NotifyEvent &) {
      RunDiagnosticBrowserInstallAction();
    });
  }
  if (auto *button = mgr->FindControl("btnDiagBrowserInstallRefresh")) {
    diagnosticBrowserInstallRefreshButtons_.push_back(button);
    button->Bind("click", [this](const wxui::NotifyEvent &) {
      RefreshDiagnosticBrowserInstallInstalledCores();
    });
  }

  SetDiagnosticBrowserInstallBusy(diagnosticBrowserInstallActionRunning_);
}

std::vector<BroSDK::InitResponse::BrowserCore>
MainFrame::GetSortedInstalledBrowserInstallCores() const {
  std::vector<BroSDK::InitResponse::BrowserCore> cores =
      BroSDK::Get().GetInstalledBrowserCores();
  for (const auto &installedCore : diagnosticBrowserInstallInstalledCores_) {
    if (installedCore.major <= 0) {
      continue;
    }
    const std::string coreKey = BrowserInstallCoreKey(installedCore);
    auto existingIt = std::find_if(
        cores.begin(), cores.end(),
        [&](const BroSDK::InitResponse::BrowserCore &existing) {
          return BrowserInstallCoreKey(existing) == coreKey;
        });
    if (existingIt == cores.end()) {
      cores.push_back(installedCore);
    } else if (BrowserInstallCoreMd5(*existingIt).empty() &&
               !BrowserInstallCoreMd5(installedCore).empty()) {
      existingIt->md5 = installedCore.md5;
    }
  }
  cores.erase(std::remove_if(cores.begin(), cores.end(),
                             [](const auto &core) {
                               return core.major <= 0;
                             }),
              cores.end());
  std::stable_sort(
      cores.begin(), cores.end(),
      [](const BroSDK::InitResponse::BrowserCore &left,
         const BroSDK::InitResponse::BrowserCore &right) {
        const std::string leftType =
            ToLowerAscii(left.type.empty() ? "chrome" : left.type);
        const std::string rightType =
            ToLowerAscii(right.type.empty() ? "chrome" : right.type);
        if (leftType != rightType) {
          return leftType < rightType;
        }
        return left.major > right.major;
      });
  return cores;
}

void MainFrame::PopulateBrowserInstallCacheCleanupControls() {
  wxui::UIManager *mgr = browserInstallCacheCleanupDialogMgr_;
  if (!mgr)
    return;

  browserInstallCacheCleanupCoreList_ = dynamic_cast<wxui::List *>(
      mgr->FindControl("browserCacheCleanupCoreList"));
  browserInstallCacheCleanupAllOption_ = dynamic_cast<wxui::Option *>(
      mgr->FindControl("browserCacheCleanupAll"));
  browserInstallCacheCleanupSelectedOption_ = dynamic_cast<wxui::Option *>(
      mgr->FindControl("browserCacheCleanupSelected"));
  browserInstallCacheCleanupStatusLabel_ =
      mgr->FindControl("browserCacheCleanupStatusText");

  diagnosticBrowserInstallInstalledCores_ =
      BroSDK::Get().GetInstalledBrowserCores();
  const auto installedCores = GetSortedInstalledBrowserInstallCores();
  const bool selectedMode = browserInstallCacheCleanupSelectedOption_ &&
                            browserInstallCacheCleanupSelectedOption_
                                ->IsSelected();

  if (browserInstallCacheCleanupCoreList_) {
    browserInstallCacheCleanupCoreList_->ClearItems();
    if (installedCores.empty()) {
      auto row = std::make_shared<wxui::ListContainerElement>();
      auto label = std::make_shared<wxui::Label>();
      label->SetAttribute("height", "34");
      label->SetAttribute("textpadding", "6,0,8,0");
      label->SetAttribute("textcolor", "#FFB8C2CC");
      label->SetAttribute("align", "left");
      label->SetAttribute("valign", "center");
      label->SetText(LocalizedCopy(
          "未发现已安装浏览器版本；可切换为全部清理处理残留 .cache。",
          "未發現已安裝瀏覽器版本；可切換為全部清理處理殘留 .cache。",
          "No installed browser version was found; use all-cache cleanup for "
          "leftover .cache files."));
      row->Add(std::move(label));
      row->SetEnabled(false);
      browserInstallCacheCleanupCoreList_->AppendContainerItem(std::move(row),
                                                               36);
    } else {
      int index = 0;
      for (const auto &core : installedCores) {
        auto row = std::make_shared<wxui::ListContainerElement>();
        auto option = std::make_shared<wxui::Option>();
        option->SetAttribute("name",
                             "browserCacheCleanupCore" +
                                 std::to_string(index));
        option->SetAttribute("height", "34");
        option->SetAttribute("optionstyle", "checkbox");
        option->SetAttribute("selected", "false");
        option->SetAttribute("cancelselected", "true");
        option->SetAttribute("textpadding", "6,0,8,0");
        option->SetAttribute("textcolor", "#FFE7ECEF");
        option->SetAttribute("disabledtextcolor", "#FF8C96A3");
        option->SetAttribute("selectedtextcolor", "#FFFFFFFF");
        option->SetAttribute("selectedbkcolor", "#FF8A2A00");
        option->SetAttribute("bordercolor", "#FF64748B");
        option->SetText(BrowserInstallCoreLabel(core));
        option->SetEnabled(selectedMode);
        option->Bind("click", [this](const wxui::NotifyEvent &) {
          UpdateBrowserInstallCacheCleanupSelection();
        });
        row->Add(std::move(option));
        row->SetEnabled(selectedMode);
        browserInstallCacheCleanupCoreList_->AppendContainerItem(std::move(row),
                                                                 36);
        ++index;
      }
    }
  }

  UpdateBrowserInstallCacheCleanupSelection();
  SetBrowserInstallCacheCleanupBusy(browserInstallCacheCleanupActionRunning_);
}

void MainFrame::BindBrowserInstallCacheCleanupControls() {
  wxui::UIManager *mgr = browserInstallCacheCleanupDialogMgr_;
  if (!mgr)
    return;

  browserInstallCacheCleanupActionButtons_.clear();
  browserInstallCacheCleanupRefreshButtons_.clear();
  browserInstallCacheCleanupAllOption_ = dynamic_cast<wxui::Option *>(
      mgr->FindControl("browserCacheCleanupAll"));
  browserInstallCacheCleanupSelectedOption_ = dynamic_cast<wxui::Option *>(
      mgr->FindControl("browserCacheCleanupSelected"));
  if (browserInstallCacheCleanupAllOption_) {
    browserInstallCacheCleanupAllOption_->Bind(
        "click", [this](const wxui::NotifyEvent &) {
          UpdateBrowserInstallCacheCleanupSelection();
        });
  }
  if (browserInstallCacheCleanupSelectedOption_) {
    browserInstallCacheCleanupSelectedOption_->Bind(
        "click", [this](const wxui::NotifyEvent &) {
          UpdateBrowserInstallCacheCleanupSelection();
        });
  }
  if (auto *button = mgr->FindControl("btnBrowserCacheCleanupRun")) {
    browserInstallCacheCleanupActionButtons_.push_back(button);
    button->Bind("click", [this](const wxui::NotifyEvent &) {
      RunBrowserInstallCacheCleanupAction();
    });
  }
  if (auto *button = mgr->FindControl("btnBrowserCacheCleanupRefresh")) {
    browserInstallCacheCleanupRefreshButtons_.push_back(button);
    button->Bind("click", [this](const wxui::NotifyEvent &) {
      RefreshBrowserInstallCacheCleanupInstalledCores();
    });
  }

  SetBrowserInstallCacheCleanupBusy(browserInstallCacheCleanupActionRunning_);
}

std::vector<BroSDK::InitResponse::BrowserCore>
MainFrame::GetSelectedDiagnosticBrowserInstallCores() const {
  std::vector<BroSDK::InitResponse::BrowserCore> selected;
  if (!diagBrowserInstallCoreList_) {
    return selected;
  }
  std::size_t rowIndex = 0;
  for (std::size_t index = 0;
       index < diagnosticBrowserInstallAvailableCores_.size(); ++index) {
    const auto &core = diagnosticBrowserInstallAvailableCores_[index];
    if (core.major <= 0) {
      continue;
    }
    auto *row = dynamic_cast<wxui::ListContainerElement *>(
        diagBrowserInstallCoreList_->GetChild(rowIndex++));
    auto *option =
        row && row->ChildCount() > 0
            ? dynamic_cast<wxui::Option *>(row->GetChild(0))
            : nullptr;
    if (!option || !option->IsSelected() ||
        IsDiagnosticBrowserInstallCoreInstalled(core)) {
      continue;
    }
    selected.push_back(core);
  }
  return selected;
}

std::vector<BroSDK::InitResponse::BrowserCore>
MainFrame::GetSelectedBrowserInstallCacheCleanupCores() const {
  std::vector<BroSDK::InitResponse::BrowserCore> selected;
  if (!browserInstallCacheCleanupCoreList_) {
    return selected;
  }

  const auto installedCores = GetSortedInstalledBrowserInstallCores();
  std::size_t rowIndex = 0;
  for (const auto &core : installedCores) {
    if (core.major <= 0) {
      continue;
    }
    auto *row = dynamic_cast<wxui::ListContainerElement *>(
        browserInstallCacheCleanupCoreList_->GetChild(rowIndex++));
    auto *option =
        row && row->ChildCount() > 0
            ? dynamic_cast<wxui::Option *>(row->GetChild(0))
            : nullptr;
    if (option && option->IsSelected()) {
      selected.push_back(core);
    }
  }
  return selected;
}

bool MainFrame::IsDiagnosticBrowserInstallCoreInstalled(
    const BroSDK::InitResponse::BrowserCore &core) const {
  if (core.major <= 0) {
    return false;
  }
  const std::string coreKey = BrowserInstallCoreKey(core);
  const std::string onlineMd5 = BrowserInstallCoreMd5(core);
  if (onlineMd5.empty()) {
    return false;
  }
  return std::any_of(
      diagnosticBrowserInstallInstalledCores_.begin(),
      diagnosticBrowserInstallInstalledCores_.end(),
      [&](const BroSDK::InitResponse::BrowserCore &installed) {
        return BrowserInstallCoreKey(installed) == coreKey &&
               BrowserInstallCoreMd5(installed) == onlineMd5;
      });
}

void MainFrame::MarkDiagnosticBrowserInstallCoreInstalled(
    const BroSDK::InitResponse::BrowserCore &core) {
  if (core.major <= 0) {
    return;
  }

  BroSDK::InitResponse::BrowserCore installedCore = core;
  const std::string coreKey = BrowserInstallCoreKey(core);
  const auto availableIt = std::find_if(
      diagnosticBrowserInstallAvailableCores_.begin(),
      diagnosticBrowserInstallAvailableCores_.end(),
      [&](const BroSDK::InitResponse::BrowserCore &available) {
        return BrowserInstallCoreKey(available) == coreKey;
      });
  if (availableIt != diagnosticBrowserInstallAvailableCores_.end() &&
      !BrowserInstallCoreMd5(*availableIt).empty()) {
    installedCore.md5 = availableIt->md5;
  }
  if (BrowserInstallCoreMd5(installedCore).empty()) {
    return;
  }

  auto installedIt = std::find_if(
      diagnosticBrowserInstallInstalledCores_.begin(),
      diagnosticBrowserInstallInstalledCores_.end(),
      [&](const BroSDK::InitResponse::BrowserCore &installed) {
        return BrowserInstallCoreKey(installed) == coreKey;
      });
  if (installedIt == diagnosticBrowserInstallInstalledCores_.end()) {
    diagnosticBrowserInstallInstalledCores_.push_back(std::move(installedCore));
  } else {
    *installedIt = std::move(installedCore);
  }
}

std::string
MainFrame::BuildDiagnosticBrowserInstallRequestJsonFromControls() const {
  wxui::UIManager *mgr =
      browserInstallDialogMgr_ ? browserInstallDialogMgr_ : uiMgr_;
  if (!mgr)
    return {};
  const auto selected = GetSelectedDiagnosticBrowserInstallCores();
  if (selected.empty()) {
    return {};
  }
  return BuildBrowserInstallRequestJson(selected);
}

std::string
MainFrame::BuildBrowserInstallCacheCleanupRequestJsonFromControls() const {
  wxui::UIManager *mgr = browserInstallCacheCleanupDialogMgr_;
  if (!mgr)
    return {};
  const bool cleanupAll = !browserInstallCacheCleanupSelectedOption_ ||
                          !browserInstallCacheCleanupSelectedOption_
                               ->IsSelected();
  const auto selected = GetSelectedBrowserInstallCacheCleanupCores();
  if (!cleanupAll && selected.empty()) {
    return {};
  }
  return BuildBrowserCleanupCoreCacheRequestJson(selected, cleanupAll);
}

void MainFrame::UpdateDiagnosticBrowserInstallSelection() {
  wxui::UIManager *mgr =
      browserInstallDialogMgr_ ? browserInstallDialogMgr_ : uiMgr_;
  if (!mgr)
    return;
  if (diagnosticBrowserInstallActionRunning_ ||
      diagnosticBrowserInstallRefreshRunning_)
    return;

  const std::string request =
      BuildDiagnosticBrowserInstallRequestJsonFromControls();
  const auto selected = GetSelectedDiagnosticBrowserInstallCores();
  const bool canInstall = !selected.empty() &&
                          !diagnosticBrowserInstallActionRunning_ &&
                          !diagnosticBrowserInstallRefreshRunning_;
  for (auto *button : diagnosticBrowserInstallActionButtons_) {
    if (button) {
      button->SetEnabled(canInstall);
    }
  }
  if (diagnosticBrowserInstallAvailableCores_.empty()) {
    const std::string message =
        "SDK 初始化结果未返回 brwSupportedMajors，无法生成安装版本列表。";
    if (diagnosticStatusLabel_ && diagnosticsTabs_ &&
        diagnosticsTabs_->GetSelectedItem() == "diagnosticTabBrowserInstall") {
      diagnosticStatusLabel_->SetText(message);
    }
    SetDiagnosticBrowserInstallProgress(0, message, true);
  } else if (request.empty() || selected.empty()) {
    const std::string message = "请选择至少一个可安装浏览器内核。";
    if (diagnosticStatusLabel_ && diagnosticsTabs_ &&
        diagnosticsTabs_->GetSelectedItem() == "diagnosticTabBrowserInstall") {
      diagnosticStatusLabel_->SetText(message);
    }
    SetDiagnosticBrowserInstallProgress(0, message, true);
  } else {
    SetDiagnosticBrowserInstallProgress(
        0,
        Format("已选择 {} 个内核：{}，等待点击安装。",
               static_cast<int>(selected.size()),
               StringFromUtf8(JoinBrowserInstallCoreLabels(selected)))
            .Utf8());
  }
  RequestUiLayoutRefresh();
}

void MainFrame::UpdateBrowserInstallCacheCleanupSelection() {
  wxui::UIManager *mgr = browserInstallCacheCleanupDialogMgr_;
  if (!mgr)
    return;
  if (browserInstallCacheCleanupActionRunning_ ||
      browserInstallCacheCleanupRefreshRunning_)
    return;

  const bool selectedMode = browserInstallCacheCleanupSelectedOption_ &&
                            browserInstallCacheCleanupSelectedOption_
                                ->IsSelected();
  const auto installedCores = GetSortedInstalledBrowserInstallCores();
  const auto selectedCores = GetSelectedBrowserInstallCacheCleanupCores();
  const bool canCleanup = !selectedMode || !selectedCores.empty();
  for (auto *button : browserInstallCacheCleanupActionButtons_) {
    if (button) {
      button->SetEnabled(canCleanup);
    }
  }

  const bool listEnabled = selectedMode && !installedCores.empty();
  if (browserInstallCacheCleanupCoreList_) {
    browserInstallCacheCleanupCoreList_->SetEnabled(listEnabled);
    for (std::size_t index = 0; index < installedCores.size(); ++index) {
      if (auto *child = browserInstallCacheCleanupCoreList_->GetChild(index)) {
        child->SetEnabled(listEnabled);
        if (auto *row = dynamic_cast<wxui::ListContainerElement *>(child)) {
          for (std::size_t childIndex = 0; childIndex < row->ChildCount();
               ++childIndex) {
            if (auto *rowChild = row->GetChild(childIndex)) {
              rowChild->SetEnabled(listEnabled);
            }
          }
        }
      }
    }
  }

  std::string message;
  bool failed = false;
  if (!selectedMode) {
    message = LocalizedCopy("将清理 .cache 下所有安装缓存。",
                            "將清理 .cache 下所有安裝快取。",
                            "All .cache install files will be removed.");
  } else if (installedCores.empty()) {
    message = LocalizedCopy(
        "未发现已安装浏览器版本；可切换为全部清理处理残留 .cache。",
        "未發現已安裝瀏覽器版本；可切換為全部清理處理殘留 .cache。",
        "No installed browser version was found; use all-cache cleanup for "
        "leftover .cache files.");
    failed = true;
  } else if (selectedCores.empty()) {
    message = LocalizedCopy("请选择至少一个已安装浏览器版本。",
                            "請選擇至少一個已安裝瀏覽器版本。",
                            "Select at least one installed browser version.");
    failed = true;
  } else {
    message = Format("将清理 {} 个版本的安装缓存：{}。",
                     static_cast<int>(selectedCores.size()),
                     StringFromUtf8(JoinBrowserInstallCoreLabels(
                         selectedCores)))
                  .Utf8();
  }
  if (browserInstallCacheCleanupStatusLabel_) {
    browserInstallCacheCleanupStatusLabel_->SetAttribute(
        "textcolor", failed ? "#FFFF6B6B" : "#FFB8C2CC");
    browserInstallCacheCleanupStatusLabel_->SetText(message);
  }
  RequestUiLayoutRefresh();
}

void MainFrame::SetDiagnosticBrowserInstallProgress(int percent,
                                                    const std::string &status,
                                                    bool failed) {
  const int clamped = std::clamp(percent, 0, 100);
  if (diagBrowserInstallProgress_) {
    diagBrowserInstallProgress_->SetAttribute(
        "textcolor", failed ? "#FFEF4444" : "#FF22C55E");
    diagBrowserInstallProgress_->SetValue(clamped);
  }
  if (diagBrowserInstallProgressPercentLabel_) {
    diagBrowserInstallProgressPercentLabel_->SetAttribute(
        "textcolor", failed ? "#FFFF6B6B" : "#FFE7ECEF");
    diagBrowserInstallProgressPercentLabel_->SetText(
        Format("{}%", clamped).Utf8());
  }
  if (diagBrowserInstallProgressLabel_) {
    diagBrowserInstallProgressLabel_->SetAttribute(
        "textcolor", failed ? "#FFFF6B6B" : "#FFB8C2CC");
    diagBrowserInstallProgressLabel_->SetText(status);
  }
  RequestUiLayoutRefresh();
}

void MainFrame::SetDiagnosticBrowserInstallBusy(bool busy) {
  diagnosticBrowserInstallActionRunning_ = busy;
  const bool hasVersion = !diagnosticBrowserInstallAvailableCores_.empty();
  const bool hasSelection = !GetSelectedDiagnosticBrowserInstallCores().empty();
  for (auto *button : diagnosticBrowserInstallActionButtons_) {
    if (button)
      button->SetEnabled(!busy && !diagnosticBrowserInstallRefreshRunning_ &&
                         hasVersion && hasSelection);
  }
  for (auto *button : diagnosticBrowserInstallRefreshButtons_) {
    if (button)
      button->SetEnabled(!busy && !diagnosticBrowserInstallRefreshRunning_);
  }
  if (diagBrowserInstallCoreList_) {
    diagBrowserInstallCoreList_->SetEnabled(
        !busy && !diagnosticBrowserInstallRefreshRunning_ && hasVersion);
    std::size_t rowIndex = 0;
    for (std::size_t index = 0;
         index < diagnosticBrowserInstallAvailableCores_.size(); ++index) {
      const auto &core = diagnosticBrowserInstallAvailableCores_[index];
      if (core.major <= 0) {
        continue;
      }
      const bool installed = IsDiagnosticBrowserInstallCoreInstalled(core);
      const bool enabled = !busy && !diagnosticBrowserInstallRefreshRunning_ &&
                           hasVersion && !installed;
      if (auto *child = diagBrowserInstallCoreList_->GetChild(rowIndex++)) {
        child->SetEnabled(enabled);
        if (auto *row = dynamic_cast<wxui::ListContainerElement *>(child)) {
          for (std::size_t childIndex = 0; childIndex < row->ChildCount();
               ++childIndex) {
            if (auto *rowChild = row->GetChild(childIndex)) {
              rowChild->SetEnabled(enabled);
            }
          }
        }
      }
    }
  }
  RequestUiLayoutRefresh();
}

void MainFrame::SetDiagnosticBrowserInstallRefreshBusy(bool busy) {
  diagnosticBrowserInstallRefreshRunning_ = busy;
  SetDiagnosticBrowserInstallBusy(diagnosticBrowserInstallActionRunning_);
}

void MainFrame::AttachBrowserInstallUi(wxui::UIManager *mgr) {
  browserInstallDialogMgr_ = mgr;
  diagBrowserInstallCoreList_ =
      mgr ? dynamic_cast<wxui::List *>(
                mgr->FindControl("diagBrowserInstallCoreList"))
          : nullptr;
  diagBrowserInstallProgress_ =
      mgr ? dynamic_cast<wxui::Progress *>(
                mgr->FindControl("diagBrowserInstallProgress"))
          : nullptr;
  diagBrowserInstallProgressPercentLabel_ =
      mgr ? mgr->FindControl("diagBrowserInstallProgressPercent") : nullptr;
  diagBrowserInstallProgressLabel_ =
      mgr ? mgr->FindControl("diagBrowserInstallProgressLabel") : nullptr;
  diagnosticBrowserInstallActionButtons_.clear();
  diagnosticBrowserInstallRefreshButtons_.clear();
}

void MainFrame::SetBrowserInstallCacheCleanupBusy(bool busy) {
  browserInstallCacheCleanupActionRunning_ = busy;
  const bool selectedMode = browserInstallCacheCleanupSelectedOption_ &&
                            browserInstallCacheCleanupSelectedOption_
                                ->IsSelected();
  const bool hasInstalled =
      !GetSortedInstalledBrowserInstallCores().empty();
  const bool hasSelection =
      !GetSelectedBrowserInstallCacheCleanupCores().empty();
  const bool canCleanup =
      !busy && !browserInstallCacheCleanupRefreshRunning_ &&
      (!selectedMode || hasSelection);
  for (auto *button : browserInstallCacheCleanupActionButtons_) {
    if (button)
      button->SetEnabled(canCleanup);
  }
  for (auto *button : browserInstallCacheCleanupRefreshButtons_) {
    if (button)
      button->SetEnabled(!busy && !browserInstallCacheCleanupRefreshRunning_);
  }
  if (browserInstallCacheCleanupAllOption_) {
    browserInstallCacheCleanupAllOption_->SetEnabled(
        !busy && !browserInstallCacheCleanupRefreshRunning_);
  }
  if (browserInstallCacheCleanupSelectedOption_) {
    browserInstallCacheCleanupSelectedOption_->SetEnabled(
        !busy && !browserInstallCacheCleanupRefreshRunning_);
  }
  const bool listEnabled = !busy && !browserInstallCacheCleanupRefreshRunning_ &&
                           selectedMode && hasInstalled;
  if (browserInstallCacheCleanupCoreList_) {
    browserInstallCacheCleanupCoreList_->SetEnabled(listEnabled);
    const auto installedCores = GetSortedInstalledBrowserInstallCores();
    for (std::size_t index = 0; index < installedCores.size(); ++index) {
      if (auto *child = browserInstallCacheCleanupCoreList_->GetChild(index)) {
        child->SetEnabled(listEnabled);
        if (auto *row = dynamic_cast<wxui::ListContainerElement *>(child)) {
          for (std::size_t childIndex = 0; childIndex < row->ChildCount();
               ++childIndex) {
            if (auto *rowChild = row->GetChild(childIndex)) {
              rowChild->SetEnabled(listEnabled);
            }
          }
        }
      }
    }
  }
  RequestUiLayoutRefresh();
}

void MainFrame::SetBrowserInstallCacheCleanupRefreshBusy(bool busy) {
  browserInstallCacheCleanupRefreshRunning_ = busy;
  SetBrowserInstallCacheCleanupBusy(browserInstallCacheCleanupActionRunning_);
}

void MainFrame::AttachBrowserInstallCacheCleanupUi(wxui::UIManager *mgr) {
  browserInstallCacheCleanupDialogMgr_ = mgr;
  browserInstallCacheCleanupCoreList_ =
      mgr ? dynamic_cast<wxui::List *>(
                mgr->FindControl("browserCacheCleanupCoreList"))
          : nullptr;
  browserInstallCacheCleanupAllOption_ =
      mgr ? dynamic_cast<wxui::Option *>(
                mgr->FindControl("browserCacheCleanupAll"))
          : nullptr;
  browserInstallCacheCleanupSelectedOption_ =
      mgr ? dynamic_cast<wxui::Option *>(
                mgr->FindControl("browserCacheCleanupSelected"))
          : nullptr;
  browserInstallCacheCleanupStatusLabel_ =
      mgr ? mgr->FindControl("browserCacheCleanupStatusText") : nullptr;
  browserInstallCacheCleanupActionButtons_.clear();
  browserInstallCacheCleanupRefreshButtons_.clear();
}

void MainFrame::RunBrowserInstallCacheCleanupAction() {
  if (browserInstallCacheCleanupActionRunning_) {
    AppendDiagnosticLog(
        "== BrowserCacheCleanup ==\n已有安装缓存清理正在执行，请稍候。");
    return;
  }
  if (!BroSDK::Get().IsInitialized()) {
    const std::string errorMessage = "SDK 尚未初始化，请先完成 BroSDK 初始化。";
    if (browserInstallCacheCleanupStatusLabel_) {
      browserInstallCacheCleanupStatusLabel_->SetText(errorMessage);
    }
    if (environmentListStatus_) {
      environmentListStatus_->SetText(errorMessage);
    }
    if (diagnosticStatusLabel_) {
      diagnosticStatusLabel_->SetText(errorMessage);
    }
    AppendDiagnosticLog("== BrowserCacheCleanup ==\n" + errorMessage);
    RequestUiLayoutRefresh();
    return;
  }

  const bool cleanupAll = !browserInstallCacheCleanupSelectedOption_ ||
                          !browserInstallCacheCleanupSelectedOption_
                               ->IsSelected();
  const auto selectedCores = GetSelectedBrowserInstallCacheCleanupCores();
  if (!cleanupAll && selectedCores.empty()) {
    const std::string errorMessage = "请选择至少一个已安装浏览器版本。";
    if (browserInstallCacheCleanupStatusLabel_) {
      browserInstallCacheCleanupStatusLabel_->SetText(errorMessage);
    }
    AppendDiagnosticLog("== BrowserCacheCleanup 参数校验失败 ==\n" +
                        errorMessage);
    RequestUiLayoutRefresh();
    return;
  }

  const std::string request =
      BuildBrowserCleanupCoreCacheRequestJson(selectedCores, cleanupAll);
  std::string errorMessage;
  if (!ValidateJsonPayload(request, &errorMessage)) {
    if (browserInstallCacheCleanupStatusLabel_) {
      browserInstallCacheCleanupStatusLabel_->SetText(errorMessage);
    }
    AppendDiagnosticLog(Format("== BrowserCacheCleanup 参数校验失败 ==\n{}\n",
                               StringFromUtf8(errorMessage))
                            .Utf8());
    RequestUiLayoutRefresh();
    return;
  }

  SetBrowserInstallCacheCleanupBusy(true);
  const std::string targetText =
      cleanupAll
          ? std::string("全部安装缓存")
          : Format("{} 个版本：{}",
                   static_cast<int>(selectedCores.size()),
                   StringFromUtf8(JoinBrowserInstallCoreLabels(
                       selectedCores)))
                .Utf8();
  const std::string message =
      Format("正在清理 {}...", StringFromUtf8(targetText)).Utf8();
  if (browserInstallCacheCleanupStatusLabel_) {
    browserInstallCacheCleanupStatusLabel_->SetAttribute("textcolor",
                                                        "#FFB8C2CC");
    browserInstallCacheCleanupStatusLabel_->SetText(message);
  }
  if (environmentListStatus_) {
    environmentListStatus_->SetText(message);
  }
  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText("BrowserCleanup 正在清理安装缓存...");
  }
  AppendDiagnosticLog(
      Format("== BrowserCacheCleanup 请求 ==\ntarget: {}\nrequest:\n{}",
             StringFromUtf8(targetText), StringFromUtf8(PrettyJsonOrRaw(
                                             request)))
          .Utf8());

  PersistRuntimeRequest("environment-list", "browser-cache-cleanup",
                        "Browser / BrowserCleanup", PrettyJsonOrRaw(request));

  auto asyncUiEnabled = asyncUiEnabled_;
  std::thread([this, asyncUiEnabled, request] {
    BroSDK::Result result;
    const bool called = BroSDK::Get().BrowserCleanup(request, &result);
    if (!called && result.message.empty()) {
      result.ok = false;
      result.message = "BroSDK BrowserCleanup 调用失败。";
    }
    CallAfterIfAlive(asyncUiEnabled, [this, request, result] {
      OnBrowserInstallCacheCleanupResult(request, result);
    });
  }).detach();
}

void MainFrame::OnBrowserInstallCacheCleanupResult(
    const std::string &request, const BroSDK::Result &result) {
  const std::string prettyRequest = PrettyJsonOrRaw(request);
  PersistRuntimeResult("environment-list", "browser-cache-cleanup",
                       "Browser / BrowserCleanup", prettyRequest, result);
  SetBrowserInstallCacheCleanupBusy(false);

  const std::string response = result.response.Utf8();
  const std::string displayResponse =
      response.empty() ? result.message.Utf8() : PrettyJsonOrRaw(response);
  const std::string message =
      result.ok
          ? std::string("安装缓存清理完成。")
          : (result.message.Utf8().empty()
                 ? std::string("安装缓存清理失败。")
                 : result.message.Utf8());
  if (browserInstallCacheCleanupStatusLabel_) {
    browserInstallCacheCleanupStatusLabel_->SetAttribute(
        "textcolor", result.ok ? "#FFB8C2CC" : "#FFFF6B6B");
    browserInstallCacheCleanupStatusLabel_->SetText(message);
  }
  if (environmentListStatus_) {
    environmentListStatus_->SetText(message);
  }
  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText(message);
  }
  AppendDiagnosticLog(
      Format("== BrowserCacheCleanup 结果 ==\ncode: {}\nok: {}\nmessage: "
             "{}\nresponse:\n{}\n",
             result.code, result.ok ? "true" : "false", result.message,
             StringFromUtf8(displayResponse.empty() ? "-" : displayResponse))
          .Utf8(),
      response);
  RequestUiLayoutRefresh();
}

void MainFrame::RunDiagnosticBrowserInstallAction() {
  if (diagnosticBrowserInstallActionRunning_) {
    AppendDiagnosticLog(
        "== BrowserInstall ==\n已有浏览器安装任务正在提交，请稍候。");
    return;
  }
  if (!BroSDK::Get().IsInitialized()) {
    const std::string errorMessage = "SDK 尚未初始化，请先完成 BroSDK 初始化。";
    if (diagnosticStatusLabel_)
      diagnosticStatusLabel_->SetText(errorMessage);
    AppendDiagnosticLog(Format("== BrowserInstall 参数校验失败 ==\n{}\n",
                               StringFromUtf8(errorMessage))
                            .Utf8());
    RequestUiLayoutRefresh();
    return;
  }

  wxui::UIManager *mgr =
      browserInstallDialogMgr_ ? browserInstallDialogMgr_ : uiMgr_;
  (void)mgr;
  const auto selectedCores = GetSelectedDiagnosticBrowserInstallCores();
  if (selectedCores.empty()) {
    const std::string errorMessage =
        diagnosticBrowserInstallAvailableCores_.empty()
            ? "请选择 SDK 初始化返回的可安装浏览器内核版本。"
            : "请选择至少一个可安装浏览器内核。";
    if (diagnosticStatusLabel_)
      diagnosticStatusLabel_->SetText(errorMessage);
    AppendDiagnosticLog(Format("== BrowserInstall 参数校验失败 ==\n{}\n",
                               StringFromUtf8(errorMessage))
                            .Utf8());
    RequestUiLayoutRefresh();
    return;
  }

  const std::string request = BuildBrowserInstallRequestJson(selectedCores);
  std::string errorMessage;
  if (!ValidateJsonPayload(request, &errorMessage)) {
    if (diagnosticStatusLabel_)
      diagnosticStatusLabel_->SetText(errorMessage);
    AppendDiagnosticLog(Format("== BrowserInstall 参数校验失败 ==\n{}\n",
                               StringFromUtf8(errorMessage))
                            .Utf8());
    RequestUiLayoutRefresh();
    return;
  }

  diagnosticBrowserInstallActiveCores_ = selectedCores;
  diagnosticBrowserInstallProgressByCore_.clear();
  for (const auto &core : diagnosticBrowserInstallActiveCores_) {
    diagnosticBrowserInstallProgressByCore_[BrowserInstallCoreKey(core)] = 0;
  }
  SetDiagnosticBrowserInstallBusy(true);
  SetDiagnosticBrowserInstallProgress(
      3,
      Format("正在提交 {} 个内核的安装任务：{}...",
             static_cast<int>(selectedCores.size()),
             StringFromUtf8(JoinBrowserInstallCoreLabels(selectedCores)))
          .Utf8());
  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText(
        std::string("BrowserInstall 正在提交安装任务..."));
  }
  AppendDiagnosticLog(
      Format("== BrowserInstall 请求 ==\ncores: {}\n",
             StringFromUtf8(JoinBrowserInstallCoreLabels(selectedCores)))
          .Utf8());

  PersistRuntimeRequest("diagnostic", "browser-install",
                        "Browser / BrowserInstall", request);

  auto asyncUiEnabled = asyncUiEnabled_;
  std::thread([this, asyncUiEnabled, request] {
    BroSDK::Result result;
    const bool called = BroSDK::Get().BrowserInstall(request, &result);
    if (!called && result.message.empty()) {
      result.ok = false;
      result.message = "BroSDK 浏览器安装调用失败。";
    }
    CallAfterIfAlive(asyncUiEnabled, [this, request, result] {
      OnDiagnosticBrowserInstallResult(request, result);
    });
  }).detach();
}

void MainFrame::OnDiagnosticBrowserInstallResult(const std::string &request,
                                                 const BroSDK::Result &result) {
  PersistRuntimeResult("diagnostic", "browser-install",
                       "Browser / BrowserInstall", request, result);

  const std::string response = result.response.Utf8();
  const std::string displayResponse =
      response.empty() ? result.message.Utf8() : response;
  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText(std::string(
        result.ok
            ? "BrowserInstall 安装任务已受理，最终结果以 SDK Callback 为准。"
            : "BrowserInstall 安装任务提交失败。"));
  }
  if (result.ok) {
    SetDiagnosticBrowserInstallProgress(
        8, "安装任务已受理，等待 SDK 安装进度回调。");
  } else {
    SetDiagnosticBrowserInstallBusy(false);
    SetDiagnosticBrowserInstallProgress(
        0,
        result.message.Utf8().empty() ? "BrowserInstall 安装任务提交失败。"
                                      : result.message.Utf8(),
        true);
    diagnosticBrowserInstallActiveCores_.clear();
    diagnosticBrowserInstallProgressByCore_.clear();
  }
  AppendDiagnosticLog(
      Format("== BrowserInstall 提交结果 ==\ncode: {}\nok: {}\nmessage: "
             "{}\nresponse:\n{}\n",
             result.code, result.ok ? "true" : "false", result.message,
             StringFromUtf8(displayResponse.empty() ? "-" : displayResponse))
          .Utf8(),
      response);
  RequestUiLayoutRefresh();
}

void MainFrame::OnDiagnosticBrowserInstallEvent(const std::string &payload) {
  rapidjson::Document doc;
  if (payload.empty() ||
      doc.Parse(payload.data(), payload.size()).HasParseError() ||
      !doc.IsObject()) {
    return;
  }

  const std::string type = FindDisplayField(doc, {"type"});
  const rapidjson::Value *data = FindMember(doc, {"data"});
  int major = 0;
  int progress = -1;
  std::string kernelName;
  std::string kernelId;
  std::string md5;
  if (data && data->IsObject()) {
    if (const auto *majorValue = FindMember(*data, {"major"})) {
      major = JsonValueToInt(*majorValue, 0);
    }
    if (const auto *progressValue =
            FindMember(*data, {"progress", "percent"})) {
      progress = JsonValueToInt(*progressValue, -1);
    }
    kernelName = FindDisplayField(*data, {"kernelName", "kernelId", "name"});
    kernelId = FindDisplayField(*data, {"kernelId", "type"});
    md5 = FindDisplayField(*data, {"md5"});
  }
  if (progress < 0) {
    if (const auto *progressValue = FindMember(doc, {"progress", "percent"})) {
      progress = JsonValueToInt(*progressValue, -1);
    }
  }

  BroSDK::InitResponse::BrowserCore eventCore;
  eventCore.type = kernelId.empty() ? "chrome" : kernelId;
  eventCore.md5 = md5;
  eventCore.major = major;
  if (kernelId.empty() && major > 0) {
    const auto activeIt = std::find_if(
        diagnosticBrowserInstallActiveCores_.begin(),
        diagnosticBrowserInstallActiveCores_.end(),
        [&](const BroSDK::InitResponse::BrowserCore &core) {
          return core.major == major;
        });
    if (activeIt != diagnosticBrowserInstallActiveCores_.end()) {
      eventCore.type = activeIt->type;
      if (eventCore.md5.empty()) {
        eventCore.md5 = activeIt->md5;
      }
    }
  }
  const bool hasActiveCore = major > 0 && std::any_of(
                                             diagnosticBrowserInstallActiveCores_
                                                 .begin(),
                                             diagnosticBrowserInstallActiveCores_
                                                 .end(),
                                             [&](const auto &core) {
                                               return BrowserInstallCoreKey(
                                                          core) ==
                                                      BrowserInstallCoreKey(
                                                          eventCore);
                                             });
  if (!diagnosticBrowserInstallActiveCores_.empty() && major > 0 &&
      !hasActiveCore) {
    return;
  }

  const bool success = type == "browser-install-success";
  const bool failed = type == "browser-install-failed";
  const bool accepted = type == "browser-install";
  if (progress < 0) {
    progress = success ? 100 : (failed ? 0 : (accepted ? 8 : 12));
  }
  if (!success && !failed) {
    progress = std::min(progress, 99);
  }

  if (major > 0) {
    diagnosticBrowserInstallProgressByCore_[BrowserInstallCoreKey(eventCore)] =
        progress;
  }

  std::string target = "浏览器内核";
  if (major > 0) {
    target = Format("{} {}", StringFromUtf8(eventCore.type), major).Utf8();
  }
  if (!kernelName.empty()) {
    target += Format(" / {}", StringFromUtf8(kernelName)).Utf8();
  }

  const std::string message = FindDisplayField(doc, {"msg", "message"});
  std::string status;
  if (success) {
    status = Format("{} 安装完成。", StringFromUtf8(target)).Utf8();
  } else if (failed) {
    status =
        Format("{} 安装失败：{}", StringFromUtf8(target),
               StringFromUtf8(message.empty() ? "SDK 未返回错误摘要" : message))
            .Utf8();
  } else if (accepted) {
    status = Format("{} 安装任务已受理，等待下载进度。", StringFromUtf8(target))
                 .Utf8();
  } else {
    status = Format("{} 正在安装，进度 {}%。", StringFromUtf8(target), progress)
                 .Utf8();
  }

  int overallProgress = progress;
  if (!diagnosticBrowserInstallProgressByCore_.empty()) {
    int sum = 0;
    for (const auto &item : diagnosticBrowserInstallProgressByCore_) {
      sum += std::clamp(item.second, 0, 100);
    }
    overallProgress =
        sum / static_cast<int>(diagnosticBrowserInstallProgressByCore_.size());
  }
  SetDiagnosticBrowserInstallProgress(overallProgress, status, failed);
  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText(status);
  }
  if (success || failed) {
    if (success) {
      MarkDiagnosticBrowserInstallCoreInstalled(eventCore);
      PopulateDiagnosticBrowserInstallControls();
    }
    const bool allDone =
        !diagnosticBrowserInstallProgressByCore_.empty() &&
        std::all_of(diagnosticBrowserInstallProgressByCore_.begin(),
                    diagnosticBrowserInstallProgressByCore_.end(),
                    [](const auto &item) { return item.second >= 100; });
    if (failed || allDone || diagnosticBrowserInstallActiveCores_.size() <= 1) {
      SetDiagnosticBrowserInstallBusy(false);
      diagnosticBrowserInstallActiveCores_.clear();
      diagnosticBrowserInstallProgressByCore_.clear();
    } else {
      SetDiagnosticBrowserInstallBusy(true);
    }
  } else {
    SetDiagnosticBrowserInstallBusy(true);
  }
}

void MainFrame::PopulateDiagnosticEnvironmentDefaults() {
  if (!uiMgr_)
    return;
  PopulateDiagnosticOpenControls();
  SetRichEditValueUtf8(uiMgr_, "diagEnvCloseJson",
                       BuildBrowserCloseRequestJson(""));
  PopulateDiagnosticCreateControls();
  SetRichEditValueUtf8(uiMgr_, "diagEnvGetInfoJson",
                       BuildEnvGetInfoRequestJson());
  SetRichEditValueUtf8(uiMgr_, "diagEnvDestroyJson",
                       BuildDestroyEnvRequestJson(""));
  SetRichEditValueUtf8(uiMgr_, "diagEnvUpdateJson",
                       BuildEnvUpdateRequestJson(""));
}

void MainFrame::PopulateDiagnosticOpenControls() {
  if (!uiMgr_)
    return;
  SetEditValueUtf8(uiMgr_, "diagEnvOpenId", "");
  SetEditValueUtf8(uiMgr_, "diagEnvOpenUrl", kDefaultBrowserOpenUrl);
  SetEditValueUtf8(uiMgr_, "diagEnvOpenArgs",
                   "--no-first-run,--no-default-browser-check");
  UpdateDiagnosticOpenJson();
}

void MainFrame::BindDiagnosticOpenControls() {
  if (!uiMgr_)
    return;

  if (auto *refresh = uiMgr_->FindControl("btnDiagEnvOpenRefreshJson")) {
    refresh->Bind("click", [this](const wxui::NotifyEvent &) {
      UpdateDiagnosticOpenJson();
    });
  }
  if (auto *format = uiMgr_->FindControl("btnDiagEnvOpenFormatJson")) {
    format->Bind("click", [this](const wxui::NotifyEvent &) {
      ValidateDiagnosticOpenJson(true);
    });
  }
  if (auto *validate = uiMgr_->FindControl("btnDiagEnvOpenValidateJson")) {
    validate->Bind("click", [this](const wxui::NotifyEvent &) {
      ValidateDiagnosticOpenJson(false);
    });
  }
}

std::string MainFrame::BuildDiagnosticOpenRequestJsonFromControls() const {
  if (!uiMgr_)
    return BuildBrowserOpenRequestJson("");
  const std::string envId = GetEditValueUtf8(uiMgr_, "diagEnvOpenId");
  const std::vector<std::string> urls =
      SplitTextList(GetEditValueUtf8(uiMgr_, "diagEnvOpenUrl"));
  std::vector<std::string> args =
      SplitTextList(GetEditValueUtf8(uiMgr_, "diagEnvOpenArgs"));
  return BuildBrowserOpenRequestJson(envId, urls, args);
}

void MainFrame::UpdateDiagnosticOpenJson() {
  if (!uiMgr_)
    return;
  SetRichEditValueUtf8(uiMgr_, "diagEnvOpenJson",
                       BuildDiagnosticOpenRequestJsonFromControls());
}

bool MainFrame::ValidateDiagnosticOpenJson(bool format) {
  if (!uiMgr_)
    return false;

  const std::string json = GetRichEditValueUtf8(uiMgr_, "diagEnvOpenJson");
  std::string errorMessage;
  if (!ValidateJsonPayload(json, &errorMessage)) {
    if (diagnosticStatusLabel_) {
      diagnosticStatusLabel_->SetText(errorMessage);
    }
    AppendDiagnosticLog(Format("== BrowserOpen JSON 校验失败 ==\n{}\n",
                               StringFromUtf8(errorMessage))
                            .Utf8());
    RequestUiLayoutRefresh();
    return false;
  }

  if (format) {
    SetRichEditValueUtf8(uiMgr_, "diagEnvOpenJson", PrettyJsonOrRaw(json));
  }
  const char *message =
      format ? "BrowserOpen JSON 已格式化。" : "BrowserOpen JSON 校验通过。";
  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText(std::string(message));
  }
  AppendDiagnosticLog(
      Format("== BrowserOpen JSON ==\n{}\n", StringFromUtf8(message)).Utf8());
  RequestUiLayoutRefresh();
  return true;
}

void MainFrame::PopulateDiagnosticCreateControls() {
  if (!uiMgr_)
    return;

  if (auto *topic = dynamic_cast<wxui::Combo *>(
          uiMgr_->FindControl("diagEnvCreateTopic"))) {
    topic->Clear();
    for (const char *item :
         {"proxy", "x.com", "youtube", "amazon", "Akamai", "Cloudflare"}) {
      topic->AddItem(std::string_view(item));
    }
    topic->SetSelection(0);
  }
  if (auto *kernel = dynamic_cast<wxui::Combo *>(
          uiMgr_->FindControl("diagEnvCreateKernel"))) {
    kernel->Clear();
    for (const char *item : {"Chromium", "Broium", "Chrome"}) {
      kernel->AddItem(std::string_view(item));
    }
    kernel->SetSelection(2);
  }

  rapidjson::Document doc;
  const std::string defaults = BuildEnvCreateRequestJson();
  if (doc.Parse(defaults.data(), defaults.size()).HasParseError() ||
      !doc.IsObject()) {
    return;
  }
  auto getString = [](const rapidjson::Value &object, const char *name) {
    if (!object.IsObject())
      return std::string{};
    const auto it = object.FindMember(name);
    if (it == object.MemberEnd() || !it->value.IsString())
      return std::string{};
    return std::string(it->value.GetString(), it->value.GetStringLength());
  };
  SetEditValueUtf8(uiMgr_, "diagEnvCreateName", getString(doc, "envName"));
  SetEditValueUtf8(uiMgr_, "diagEnvCreateRemark", getString(doc, "remark"));
  SetEditValueUtf8(uiMgr_, "diagEnvCreateCustomerId",
                   getString(doc, "customerId"));
  SetEditValueUtf8(uiMgr_, "diagEnvCreateProxy", getString(doc, "proxy"));
  SetEditValueUtf8(uiMgr_, "diagEnvCreateBridgeProxy",
                   getString(doc, "bridgeProxy"));

  const rapidjson::Value &finger =
      doc.HasMember("finger") && doc["finger"].IsObject() ? doc["finger"] : doc;
  SetEditValueUtf8(uiMgr_, "diagEnvCreateSystem", getString(finger, "system"));
  SetComboValueUtf8(uiMgr_, "diagEnvCreateKernel", getString(finger, "kernel"));
  SetEditValueUtf8(uiMgr_, "diagEnvCreateKernel", getString(finger, "kernel"));
  SetEditValueUtf8(uiMgr_, "diagEnvCreateKernelVersion",
                   getString(finger, "kernelVersion"));
  ApplyEnvCreateKernelVersionRules(uiMgr_);
  SetEditValueUtf8(uiMgr_, "diagEnvCreateUaVersion",
                   getString(finger, "uaVersion"));
  SetEditValueUtf8(uiMgr_, "diagEnvCreateZone", getString(finger, "zone"));
  std::string languages;
  const auto language = finger.FindMember("language");
  if (language != finger.MemberEnd() && language->value.IsArray()) {
    for (const auto &item : language->value.GetArray()) {
      if (!item.IsString())
        continue;
      if (!languages.empty())
        languages += ",";
      languages.append(item.GetString(), item.GetStringLength());
    }
  }
  SetEditValueUtf8(uiMgr_, "diagEnvCreateLanguage", languages);

  UpdateDiagnosticCreateJson();
}

void MainFrame::RestoreSuccessfulParameters() {
  if (!uiMgr_)
    return;

  const auto params = Config::Get().GetUiParams();
  auto find = [&](const char *name) -> const String * {
    const auto it = params.find(name);
    return it == params.end() ? nullptr : &it->second;
  };
  auto restoreEdit = [&](const char *name) {
    if (const String *value = find(name)) {
      std::string text = value->Utf8();
      if (std::string_view(name) == "diagEnvOpenUrl")
        text = NormalizeBrowserOpenDefaultUrl(std::move(text));
      SetEditValueUtf8(uiMgr_, name, text);
    }
  };
  auto restoreCombo = [&](const char *name) {
    if (const String *value = find(name)) {
      SetComboValueUtf8(uiMgr_, name, value->Utf8());
    }
  };

  for (const char *name : {
           "moduleEnvId",
           "moduleUrl",
           "moduleToken",
           "diagNetDiagProxy",
           "diagNetDiagBridgeProxy",
           "diagNetDiagUrl",
           "diagEnvOpenId",
           "diagEnvOpenUrl",
           "diagEnvOpenArgs",
           "diagEnvCloseId",
           "diagEnvGetInfoId",
           "diagEnvDestroyId",
           "diagEnvUpdateId",
           "diagEnvCreateName",
           "diagEnvCreateRemark",
           "diagEnvCreateCustomerId",
           "diagEnvCreateProxy",
           "diagEnvCreateBridgeProxy",
           "diagEnvCreateSystem",
           "diagEnvCreateKernelVersion",
           "diagEnvCreateUaVersion",
           "diagEnvCreateZone",
           "diagEnvCreateLanguage",
       }) {
    restoreEdit(name);
  }
  restoreCombo("diagEnvCreateTopic");
  restoreCombo("diagEnvCreateKernel");
  ApplyEnvCreateKernelVersionRules(uiMgr_);

  if (!find("moduleToken")) {
    const BroSDK::SDKInit init = Config::Get().GetSDKInit();
    if (!init.userSig.empty()) {
      SetEditValueUtf8(uiMgr_, "moduleToken", init.userSig.Utf8());
    }
  }

  UpdateDiagnosticNetworkJson();
  UpdateDiagnosticOpenJson();
  UpdateDiagnosticCreateJson();
}

void MainFrame::SaveSuccessfulParameters(const std::string &action) {
  if (!uiMgr_)
    return;

  std::unordered_map<std::string, String> params;
  auto addEdit = [&](const char *name) {
    params[name] = StringFromUtf8(GetEditValueUtf8(uiMgr_, name));
  };
  auto addCombo = [&](const char *name) {
    params[name] = StringFromUtf8(GetComboValueUtf8(uiMgr_, name));
  };

  if (action == "network-diagnostics") {
    addEdit("diagNetDiagProxy");
    addEdit("diagNetDiagBridgeProxy");
    addEdit("diagNetDiagUrl");
  } else if (action == "diag-env-open") {
    addEdit("diagEnvOpenId");
    addEdit("diagEnvOpenUrl");
    addEdit("diagEnvOpenArgs");
  } else if (action == "diag-env-close") {
    addEdit("diagEnvCloseId");
  } else if (action == "diag-env-create") {
    addCombo("diagEnvCreateTopic");
    for (const char *name : {
             "diagEnvCreateName",
             "diagEnvCreateRemark",
             "diagEnvCreateCustomerId",
             "diagEnvCreateProxy",
             "diagEnvCreateBridgeProxy",
             "diagEnvCreateSystem",
             "diagEnvCreateKernelVersion",
             "diagEnvCreateUaVersion",
             "diagEnvCreateZone",
             "diagEnvCreateLanguage",
         }) {
      addEdit(name);
    }
    addCombo("diagEnvCreateKernel");
  } else if (action == "diag-env-getinfo") {
    addEdit("diagEnvGetInfoId");
  } else if (action == "diag-env-destroy") {
    addEdit("diagEnvDestroyId");
  } else if (action == "diag-env-update") {
    addEdit("diagEnvUpdateId");
  } else if (action == "browser-open") {
    addEdit("moduleEnvId");
    addEdit("moduleUrl");
  } else if (action == "browser-close" || action == "env-destroy") {
    addEdit("moduleEnvId");
  } else if (action == "token-update") {
    addEdit("moduleToken");
    BroSDK::SDKInit init = Config::Get().GetSDKInit();
    init.userSig = StringFromUtf8(GetModuleToken());
    Config::Get().SetSDKInit(init);
  }

  if (params.empty()) {
    return;
  }

  String saveError;
  if (!Config::Get().SaveUiParams(params, &saveError)) {
    AppendSharedLog("配置",
                    Format("== 参数备份失败 ==\n{}\n", saveError).Utf8());
    return;
  }

  AppendSharedLog("配置", Format("== 参数备份 ==\n{} 调用成功后已保存 {} "
                                 "项控件参数，下次启动会自动回填。\n",
                                 StringFromUtf8(action), params.size())
                              .Utf8());
}

void MainFrame::BindDiagnosticCreateControls() {
  if (!uiMgr_)
    return;

  auto bindValueChanged = [this](const std::string &name) {
    if (auto *ctrl = uiMgr_->FindControl(name)) {
      ctrl->Bind("valuechanged", [this](const wxui::NotifyEvent &) {
        UpdateDiagnosticCreateJson();
      });
    }
  };

  for (const char *name :
       {"diagEnvCreateName", "diagEnvCreateRemark", "diagEnvCreateCustomerId",
        "diagEnvCreateProxy", "diagEnvCreateBridgeProxy", "diagEnvCreateSystem",
        "diagEnvCreateKernelVersion", "diagEnvCreateUaVersion",
        "diagEnvCreateZone", "diagEnvCreateLanguage"}) {
    bindValueChanged(name);
  }

  for (const char *name : {"diagEnvCreateTopic", "diagEnvCreateKernel"}) {
    if (auto *control = uiMgr_->FindControl(name)) {
      control->Bind("selchanged", [this, name](const wxui::NotifyEvent &) {
        if (std::string_view(name) == "diagEnvCreateKernel") {
          ApplyEnvCreateKernelVersionRules(uiMgr_);
        }
        UpdateDiagnosticCreateJson();
      });
    }
  }
  if (auto *refresh = uiMgr_->FindControl("btnDiagEnvCreateRefreshJson")) {
    refresh->Bind("click", [this](const wxui::NotifyEvent &) {
      UpdateDiagnosticCreateJson();
    });
  }
}

std::string MainFrame::BuildDiagnosticCreateRequestJsonFromControls() const {
  return BuildEnvCreateRequestJsonFromUi(uiMgr_);
}

void MainFrame::UpdateDiagnosticCreateJson() {
  if (!uiMgr_)
    return;
  SetRichEditValueUtf8(uiMgr_, "diagEnvCreateJson",
                       BuildDiagnosticCreateRequestJsonFromControls());
}

void MainFrame::BindDiagnosticEnvironmentControls() {
  if (!uiMgr_)
    return;

  const std::vector<std::pair<std::string, std::string>> actions = {
      {"btnDiagEnvOpen", "diag-env-open"},
      {"btnDiagEnvClose", "diag-env-close"},
      {"btnDiagEnvCreate", "diag-env-create"},
      {"btnDiagEnvGetInfo", "diag-env-getinfo"},
      {"btnDiagEnvDestroy", "diag-env-destroy"},
      {"btnDiagEnvUpdate", "diag-env-update"},
  };

  diagnosticEnvironmentActionButtons_.clear();
  for (const auto &[buttonName, action] : actions) {
    if (auto *button = uiMgr_->FindControl(buttonName)) {
      diagnosticEnvironmentActionButtons_.push_back(button);
      button->Bind("click", [this, action](const wxui::NotifyEvent &) {
        RunDiagnosticEnvironmentAction(action);
      });
    }
  }
  BindDiagnosticOpenControls();
  BindDiagnosticCreateControls();
}

bool MainFrame::BuildDiagnosticEnvironmentRequest(
    const std::string &action, std::string *title, std::string *request,
    bool *refreshEnvironmentList, std::string *errorMessage) const {
  if (title)
    title->clear();
  if (request)
    request->clear();
  if (refreshEnvironmentList)
    *refreshEnvironmentList = false;
  if (errorMessage)
    errorMessage->clear();

  auto fail = [errorMessage](const std::string &message) {
    if (errorMessage)
      *errorMessage = message;
    return false;
  };
  auto readJson = [this](const std::string &name) {
    return GetRichEditValueUtf8(uiMgr_, name);
  };
  auto finishJson = [&](std::string json) {
    if (!ValidateJsonPayload(json, errorMessage))
      return false;
    if (request)
      *request = PrettyJsonOrRaw(json);
    return true;
  };
  auto requireInitialized = [&] {
    return BroSDK::Get().IsInitialized()
               ? true
               : fail("SDK 尚未初始化，请先完成 BroSDK 初始化。");
  };
  auto requireEnvId = [&](const std::string &name) {
    const std::string envId = GetEditValueUtf8(uiMgr_, name);
    if (!IsSafeEnvId(envId)) {
      fail("请输入有效的环境 ID，长度不超过 128。");
      return std::string{};
    }
    return envId;
  };

  if (!requireInitialized())
    return false;

  std::string json;
  std::string envId;
  if (action == "diag-env-open") {
    if (title)
      *title = "Environment / BrowserOpen";
    json = readJson("diagEnvOpenJson");
    return finishJson(json);
  }
  if (action == "diag-env-close") {
    if (title)
      *title = "Environment / BrowserClose";
    envId = requireEnvId("diagEnvCloseId");
    if (envId.empty())
      return false;
    json = readJson("diagEnvCloseJson");
    if (json.empty())
      json = BuildBrowserCloseRequestJson(envId);
    if (!PatchEnvironmentPayloadEnvId(action, envId, &json, errorMessage)) {
      return false;
    }
    return finishJson(json);
  }
  if (action == "diag-env-create") {
    if (title)
      *title = "Environment / CreateEnv";
    if (refreshEnvironmentList)
      *refreshEnvironmentList = true;
    json = BuildDiagnosticCreateRequestJsonFromControls();
    if (json.empty()) {
      json = readJson("diagEnvCreateJson");
    }
    if (json.empty())
      json = BuildEnvCreateRequestJson();
    return finishJson(json);
  }
  if (action == "diag-env-getinfo") {
    if (title)
      *title = "Environment / GetEnvInfo";
    envId = requireEnvId("diagEnvGetInfoId");
    if (envId.empty())
      return false;
    std::uint64_t numericEnvId = 0;
    if (!TryParseUint64(envId, &numericEnvId)) {
      return fail("getEnvInfo requires a numeric envId.");
    }
    json = readJson("diagEnvGetInfoJson");
    if (json.empty())
      json = BuildEnvGetInfoRequestJson(numericEnvId);
    if (!PatchEnvironmentPayloadEnvId(action, envId, &json, errorMessage)) {
      return false;
    }
    return finishJson(json);
  }
  if (action == "diag-env-destroy") {
    if (title)
      *title = "Environment / DestroyEnv";
    if (refreshEnvironmentList)
      *refreshEnvironmentList = true;
    envId = requireEnvId("diagEnvDestroyId");
    if (envId.empty())
      return false;
    json = readJson("diagEnvDestroyJson");
    if (json.empty())
      json = BuildDestroyEnvRequestJson(envId);
    if (!PatchEnvironmentPayloadEnvId(action, envId, &json, errorMessage)) {
      return false;
    }
    return finishJson(json);
  }
  if (action == "diag-env-update") {
    if (title)
      *title = "Environment / UpdateEnv";
    if (refreshEnvironmentList)
      *refreshEnvironmentList = true;
    envId = requireEnvId("diagEnvUpdateId");
    if (envId.empty())
      return false;
    json = readJson("diagEnvUpdateJson");
    if (json.empty())
      json = LoadEnvironmentUpdateRequestJson(envId);
    if (json.empty())
      json = BuildEnvUpdateRequestJson(envId);
    if (!PatchEnvironmentPayloadEnvId(action, envId, &json, errorMessage)) {
      return false;
    }
    return finishJson(json);
  }

  return fail("未知的环境生命周期动作。");
}

void MainFrame::SetDiagnosticEnvironmentBusy(bool busy) {
  diagnosticEnvironmentActionRunning_ = busy;
  for (auto *button : diagnosticEnvironmentActionButtons_) {
    if (button)
      button->SetEnabled(!busy);
  }
  if (environmentBatchOpenButton_) {
    environmentBatchOpenButton_->SetEnabled(kEnvironmentListBatchOpenEnabled &&
                                            !busy);
  }
  RequestUiLayoutRefresh();
}

void MainFrame::RunDiagnosticEnvironmentAction(const std::string &action) {
  if (diagnosticEnvironmentActionRunning_) {
    AppendDiagnosticLog("== 环境生命周期 ==\n已有环境操作正在执行，请稍候。");
    return;
  }

  std::string title;
  std::string request;
  std::string errorMessage;
  bool refreshEnvironmentList = false;
  if (!BuildDiagnosticEnvironmentRequest(
          action, &title, &request, &refreshEnvironmentList, &errorMessage)) {
    if (diagnosticStatusLabel_)
      diagnosticStatusLabel_->SetText(errorMessage);
    AppendDiagnosticLog(
        Format("== 参数校验失败 ==\n{}\n", StringFromUtf8(errorMessage))
            .Utf8());
    RequestUiLayoutRefresh();
    return;
  }

  RunDiagnosticEnvironmentPreparedAction(action, title, request,
                                         refreshEnvironmentList);
}

void MainFrame::RunDiagnosticEnvironmentPreparedAction(
    const std::string &action, const std::string &title,
    const std::string &request, bool refreshEnvironmentList,
    bool openRequestUpdated, bool cleanupBeforeOpen) {
  if (diagnosticEnvironmentActionRunning_) {
    AppendDiagnosticLog("== 环境生命周期 ==\n已有环境操作正在执行，请稍候。");
    return;
  }

  SetDiagnosticEnvironmentBusy(true);
  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText(
        Format("{} 正在执行...", StringFromUtf8(title)).Utf8());
  }
  AppendDiagnosticLog(Format("== {} 请求 ==\n{}", StringFromUtf8(title),
                             StringFromUtf8(request))
                          .Utf8(),
                      request);
  PersistRuntimeRequest("diagnostic", action, title, request);
  const std::string runtimeEnvId = ExtractEnvIdFromJson(request);
  const bool shouldPromote =
      action == "diag-env-open" && openRequestUpdated;
  if (!runtimeEnvId.empty() && shouldPromote) {
    MarkEnvironmentOperated(runtimeEnvId);
  }
  if (action == "diag-env-open") {
    SetEnvironmentRuntimeState(runtimeEnvId,
                               cleanupBeforeOpen ? kBrowserStatusPreparing
                                                 : kBrowserStatusStarting,
                               0,
                               cleanupBeforeOpen ? "Cleaning" : "Starting");
  } else if (action == "diag-env-close") {
    SetEnvironmentRuntimeState(runtimeEnvId, kBrowserStatusStopping, 0,
                               "Stopping");
  }

  auto asyncUiEnabled = asyncUiEnabled_;
  std::thread([this, asyncUiEnabled, action, title, request,
               refreshEnvironmentList, cleanupBeforeOpen] {
    BroSDK::Result result;
    bool called = true;
    if (action == "diag-env-open") {
      const std::string envId = ExtractEnvIdFromJson(request);
      if (cleanupBeforeOpen && !envId.empty()) {
        const std::string cleanupRequest =
            PrettyJsonOrRaw(BuildBrowserCleanupRequestJson(envId));
        PersistRuntimeRequest("diagnostic", "diag-env-cleanup-before-open",
                              "Environment / BrowserCleanup",
                              cleanupRequest);
        BroSDK::Result cleanupResult;
        const bool cleanupCalled =
            BroSDK::Get().BrowserCleanup(cleanupRequest, &cleanupResult);
        if (!cleanupCalled && cleanupResult.message.empty()) {
          cleanupResult.ok = false;
          cleanupResult.message = "BroSDK BrowserCleanup 调用失败。";
        }
        PersistRuntimeResult("diagnostic", "diag-env-cleanup-before-open",
                             "Environment / BrowserCleanup", cleanupRequest,
                             cleanupResult);
        if (!cleanupResult.ok) {
          result = cleanupResult;
          result.ok = false;
          if (result.message.empty()) {
            result.message = "启动前 BrowserCleanup 失败。";
          }
          called = false;
        } else {
          CallAfterIfAlive(asyncUiEnabled, [this, envId] {
            SetEnvironmentRuntimeState(envId, kBrowserStatusStarting, 0,
                                       "Starting");
          });
        }
      }
      if (!called) {
        // BrowserCleanup already populated result.
      } else {
        called = BroSDK::Get().BrowserOpen(request, &result);
      }
    } else if (action == "diag-env-close") {
      called = BroSDK::Get().BrowserClose(request, &result);
    } else if (action == "diag-env-cleanup") {
      called = BroSDK::Get().BrowserCleanup(request, &result);
    } else if (action == "diag-env-create") {
      called = BroSDK::Get().CreateEnv(request, &result);
    } else if (action == "diag-env-getinfo") {
      called = BroSDK::Get().GetEnvInfo(request, &result);
    } else if (action == "diag-env-destroy") {
      called = BroSDK::Get().DestroyEnv(request, &result);
    } else if (action == "diag-env-update") {
      called = BroSDK::Get().UpdateEnv(request, &result);
    } else {
      called = false;
      result.ok = false;
      result.code = -1;
      result.message = "未知的环境生命周期动作。";
    }
    if (!called && result.message.empty()) {
      result.ok = false;
      result.message = "BroSDK 调用失败。";
    }

    CallAfterIfAlive(asyncUiEnabled,
                     [this, action, title, request, result,
                      refreshEnvironmentList] {
      OnDiagnosticEnvironmentResult(action, title, request, result,
                                    refreshEnvironmentList);
    });
  }).detach();
}

void MainFrame::OnDiagnosticEnvironmentResult(const std::string &action,
                                              const std::string &title,
                                              const std::string &request,
                                              const BroSDK::Result &result,
                                              bool refreshEnvironmentList) {
  SetDiagnosticEnvironmentBusy(false);

  const std::string response = result.response.Utf8();
  const std::string displayResponse =
      response.empty() ? result.message.Utf8() : response;
  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText(
        Format("{} {}", StringFromUtf8(title),
               result.ok ? "执行完成。" : "执行失败。")
            .Utf8());
  }
  AppendDiagnosticLog(
      Format("== {} 结果 ==\ncode: {}\nok: {}\nmessage: "
             "{}\nrequest:\n{}\nresponse:\n{}\n",
             StringFromUtf8(title), result.code, result.ok ? "true" : "false",
             result.message, StringFromUtf8(request.empty() ? "-" : request),
             StringFromUtf8(displayResponse.empty() ? "-" : displayResponse))
          .Utf8(),
      response);
  PersistRuntimeResult("diagnostic", action, title, request, result);
  const std::string runtimeEnvId = ExtractEnvIdFromJson(request);
  if (action == "diag-env-destroy" && result.ok) {
    for (const auto &envId : ExtractEnvIdsFromJson(request)) {
      ForgetDestroyedEnvironment(envId);
    }
  }
  if (!runtimeEnvId.empty() && !result.ok) {
    if (action == "diag-env-open") {
      SetEnvironmentRuntimeState(runtimeEnvId, kBrowserStatusStartFailed, 0,
                                 "StartFailed");
    } else if (action == "diag-env-close") {
      SetEnvironmentRuntimeState(runtimeEnvId, kBrowserStatusStopFailed, 0,
                                 "StopFailed");
    }
  } else if (!runtimeEnvId.empty() && result.ok &&
             action == "diag-env-close") {
    SetEnvironmentRuntimeState(runtimeEnvId, kBrowserStatusStopped, 100,
                               "Stopped");
  }
  if (action == "diag-env-getinfo" && result.ok) {
    std::string dataJson;
    if (ExtractResponseDataJson(response, &dataJson, nullptr)) {
      AppDatabase::EnvironmentRecord record;
      record.envId = ExtractEnvIdFromJson(request);
      record.dataJson = dataJson;
      record.source = "GetEnvInfo";
      AppDatabase::Get().UpsertEnvironment(record);
      AppDatabase::Get().SaveEnvironmentSnapshot(record.envId, "GetEnvInfo",
                                                 dataJson);
    }
  }
  if (action == "diag-env-update" && result.ok) {
    PersistSuccessfulEnvironmentUpdateRequest(request);
  }
  if (action == "diag-env-create") {
    RememberCreatedEnvironment(request, result);
  }

  if (result.ok) {
    SaveSuccessfulParameters(action);
  }

  if (refreshEnvironmentList && action != "diag-env-destroy") {
    environmentCacheSynced_ = false;
    environmentListPage_ = 1;
    RefreshEnvironmentList();
  }
  RequestUiLayoutRefresh();
}

void MainFrame::BindCapabilityTestControls() {
  if (!uiMgr_)
    return;

  const std::vector<std::pair<std::string, std::string>> actions = {
      {"btnModuleSdkInfo", "sdk-info"},
      {"btnModuleSdkShutdown", "sdk-shutdown"},
      {"btnModuleBrowserInfo", "browser-info"},
      {"btnModuleBrowserInstall", "browser-install"},
      {"btnModuleBrowserOpen", "browser-open"},
      {"btnModuleBrowserClose", "browser-close"},
      {"btnModuleCreateEnv", "env-create"},
      {"btnModuleUpdateEnv", "env-update"},
      {"btnModulePageEnv", "env-page"},
      {"btnModuleDestroyEnv", "env-destroy"},
      {"btnModuleUpdateToken", "token-update"},
  };

  moduleActionButtons_.clear();
  for (const auto &[name, action] : actions) {
    if (auto *ctrl = uiMgr_->FindControl(name)) {
      moduleActionButtons_.push_back(ctrl);
      ctrl->Bind("click", [this, action](const wxui::NotifyEvent &) {
        RunModuleValidationAction(action);
      });
    }
  }

  if (environmentList_) {
    environmentList_->Bind("itemclick", [this](const wxui::NotifyEvent &event) {
      OnEnvironmentListItemClicked(event.param1, event.strParam);
    });
    environmentList_->Bind("itemactivate",
                           [this](const wxui::NotifyEvent &event) {
                             OnEnvironmentListItemActivated(event.param1);
                           });
    environmentList_->Bind(
        "itemcontext", [this](const wxui::NotifyEvent &event) {
          ShowEnvironmentListContextMenu(event.param1, event.x, event.y);
        });
  }
}

bool MainFrame::BuildModuleValidationRequest(const std::string &action,
                                             std::string *title,
                                             std::string *request,
                                             bool *refreshEnvironmentList,
                                             std::string *errorMessage) const {
  if (title)
    title->clear();
  if (request)
    request->clear();
  if (refreshEnvironmentList)
    *refreshEnvironmentList = false;
  if (errorMessage)
    errorMessage->clear();

  auto fail = [errorMessage](const std::string &message) {
    if (errorMessage)
      *errorMessage = message;
    return false;
  };
  auto setRequest = [request](std::string value) {
    if (request)
      *request = std::move(value);
  };
  auto requireInitialized = [&] {
    return BroSDK::Get().IsInitialized()
               ? true
               : fail("SDK 尚未初始化，请先完成 BroSDK 初始化。");
  };
  auto requireEnvId = [&]() -> std::string {
    const std::string envId = GetModuleEnvId();
    if (!IsSafeEnvId(envId)) {
      fail("请输入有效的 envId。envId 会按字符串处理，长度不超过 128。");
      return {};
    }
    return envId;
  };
  if (action == "sdk-info") {
    if (title)
      *title = "Lifecycle / SDK Info";
    return true;
  }
  if (action == "sdk-shutdown") {
    if (title)
      *title = "Lifecycle / SDK Shutdown";
    return true;
  }

  if (!requireInitialized()) {
    return false;
  }

  if (action == "browser-info") {
    if (title)
      *title = "Browser / BrowserInfo";
    return true;
  }
  if (action == "browser-install") {
    if (title)
      *title = "Browser / BrowserInstall";
    std::string raw = TrimUtf8(GetModuleRequestText());
    if (raw.empty())
      raw = "{}";
    if (!ValidateJsonPayload(raw, errorMessage))
      return false;
    setRequest(PrettyJsonOrRaw(raw));
    return true;
  }
  if (action == "browser-open") {
    if (title)
      *title = "Browser / BrowserOpen";
    const std::string envId = requireEnvId();
    if (envId.empty())
      return false;
    const std::string url = GetModuleUrl();
    if (!IsAllowedValidationUrl(url)) {
      return fail("URL 仅允许 http:// 或 https://，长度不超过 2048。");
    }
    setRequest(BuildBrowserOpenRequestJson(envId, url));
    return true;
  }
  if (action == "browser-close") {
    if (title)
      *title = "Browser / BrowserClose";
    const std::string envId = requireEnvId();
    if (envId.empty())
      return false;
    setRequest(BuildBrowserCloseRequestJson(envId));
    return true;
  }
  if (action == "env-create") {
    if (title)
      *title = "Environment / CreateEnv";
    if (refreshEnvironmentList)
      *refreshEnvironmentList = true;
    setRequest(BuildEnvCreateRequestJson());
    return true;
  }
  if (action == "env-update") {
    if (title)
      *title = "Environment / UpdateEnv";
    if (refreshEnvironmentList)
      *refreshEnvironmentList = true;
    std::string raw = TrimUtf8(GetModuleRequestText());
    if (raw.empty()) {
      const std::string envId = requireEnvId();
      if (envId.empty())
        return false;
      raw = LoadEnvironmentUpdateRequestJson(envId);
      if (raw.empty())
        raw = BuildEnvUpdateRequestJson(envId);
    } else {
      const std::string envId = GetModuleEnvId();
      if (!envId.empty()) {
        if (!IsSafeEnvId(envId)) {
          return fail("请输入有效的 envId。envId 会按字符串处理，长度不超过 128。");
        }
        if (!PatchEnvironmentPayloadEnvId("diag-env-update", envId, &raw,
                                          errorMessage)) {
          return false;
        }
      }
    }
    if (!ValidateJsonPayload(raw, errorMessage))
      return false;
    setRequest(PrettyJsonOrRaw(raw));
    return true;
  }
  if (action == "env-page") {
    if (title)
      *title = "Environment / PageEnv";
    if (refreshEnvironmentList)
      *refreshEnvironmentList = true;
    std::string raw = TrimUtf8(GetModuleRequestText());
    if (raw.empty()) {
      raw = BuildPageEnvRequestJson(environmentListPage_,
                                    kEnvironmentListPageSize);
    }
    if (!ValidateJsonPayload(raw, errorMessage))
      return false;
    setRequest(PrettyJsonOrRaw(raw));
    return true;
  }
  if (action == "env-destroy") {
    if (title)
      *title = "Environment / DestroyEnv";
    if (refreshEnvironmentList)
      *refreshEnvironmentList = true;
    std::string raw = TrimUtf8(GetModuleRequestText());
    if (raw.empty()) {
      const std::string envId = requireEnvId();
      if (envId.empty())
        return false;
      raw = BuildDestroyEnvRequestJson(envId);
    } else {
      const std::string envId = GetModuleEnvId();
      if (!envId.empty()) {
        if (!IsSafeEnvId(envId)) {
          return fail("请输入有效的 envId。envId 会按字符串处理，长度不超过 128。");
        }
        if (!PatchEnvironmentPayloadEnvId("diag-env-destroy", envId, &raw,
                                          errorMessage)) {
          return false;
        }
      }
    }
    if (!ValidateJsonPayload(raw, errorMessage))
      return false;
    setRequest(PrettyJsonOrRaw(raw));
    return true;
  }
  if (action == "token-update") {
    if (title)
      *title = "Token / UpdateToken";
    const std::string token = GetModuleToken();
    if (token.empty()) {
      return fail("请输入新的 userSig。");
    }
    if (token.size() > kMaxTokenBytes) {
      return fail("userSig 过长，请控制在 32KB 以内。");
    }
    setRequest(BuildTokenUpdateRequestJson(token));
    return true;
  }

  return fail("未知的模块验证动作。");
}

void MainFrame::RunModuleValidationAction(const std::string &action) {
  if (moduleActionRunning_) {
    SetModuleStatus("已有验证动作正在执行，请稍候。");
    return;
  }

  std::string title;
  std::string request;
  std::string errorMessage;
  bool refreshEnvironmentList = false;
  if (!BuildModuleValidationRequest(action, &title, &request,
                                    &refreshEnvironmentList, &errorMessage)) {
    SetModuleStatus(errorMessage);
    AppendModuleLog(Format("== 参数校验失败 ==\n{}\n", errorMessage).Utf8());
    return;
  }

  SetModuleRequestText(request);
  SetModuleBusy(true);
  PersistRuntimeRequest("module", action, title, request);
  SetModuleStatus(Format("{} 正在执行...", StringFromUtf8(title)).Utf8());

  auto asyncUiEnabled = asyncUiEnabled_;
  std::thread([this, asyncUiEnabled, action, title, request,
               refreshEnvironmentList] {
    BroSDK::Result result;
    bool called = true;

    if (action == "sdk-info") {
      called = BroSDK::Get().Info(&result);
    } else if (action == "sdk-shutdown") {
      BroSDK::Get().Shutdown();
      result.ok = true;
      result.code = 0;
      result.message = "SDK 已关闭。";
    } else if (action == "browser-info") {
      called = BroSDK::Get().BrowserInfo(&result);
    } else if (action == "browser-install") {
      called = BroSDK::Get().BrowserInstall(request, &result);
    } else if (action == "browser-open") {
      called = BroSDK::Get().BrowserOpen(request, &result);
    } else if (action == "browser-close") {
      called = BroSDK::Get().BrowserClose(request, &result);
    } else if (action == "env-create") {
      called = BroSDK::Get().CreateEnv(request, &result);
    } else if (action == "env-update") {
      called = BroSDK::Get().UpdateEnv(request, &result);
    } else if (action == "env-page") {
      called = BroSDK::Get().PageEnv(request, &result);
    } else if (action == "env-destroy") {
      called = BroSDK::Get().DestroyEnv(request, &result);
    } else if (action == "token-update") {
      called = BroSDK::Get().UpdateToken(request, &result);
    } else {
      result.ok = false;
      result.code = -1;
      result.message = "未知的模块验证动作。";
    }

    if (!called && result.message.empty()) {
      result.ok = false;
      result.message = "BroSDK 调用失败。";
    }

    CallAfterIfAlive(asyncUiEnabled,
                     [this, action, title, request, result,
                      refreshEnvironmentList] {
      OnModuleValidationResult(action, title, request, result,
                               refreshEnvironmentList);
    });
  }).detach();
}

void MainFrame::OnModuleValidationResult(const std::string &action,
                                         const std::string &title,
                                         const std::string &request,
                                         const BroSDK::Result &result,
                                         bool refreshEnvironmentList) {
  SetModuleBusy(false);

  const std::string response = result.response.Utf8();
  const std::string displayResponse =
      response.empty() ? result.message.Utf8() : response;
  AppendModuleLog(
      Format("== {} ==\ncode: {}\nok: {}\nmessage: "
             "{}\nrequest:\n{}\nresponse:\n{}\n",
             StringFromUtf8(title), result.code, result.ok ? "true" : "false",
             result.message, StringFromUtf8(request.empty() ? "-" : request),
             StringFromUtf8(displayResponse.empty() ? "-" : displayResponse))
          .Utf8(),
      response);
  PersistRuntimeResult("module", action, title, request, result);
  if (action == "env-page" && result.ok) {
    const auto page = ParseEnvironmentPage(result.response);
    MarkChangedEnvironmentRowsFromBackend(page.rows);
    PersistEnvironmentRows(page.rows, "PageEnv");
  }
  if (action == "env-update" && result.ok) {
    PersistSuccessfulEnvironmentUpdateRequest(request);
  }
  if (action == "env-create") {
    RememberCreatedEnvironment(request, result);
  }
  if (action == "env-destroy" && result.ok) {
    for (const auto &envId : ExtractEnvIdsFromJson(request)) {
      ForgetDestroyedEnvironment(envId);
    }
  }
  SetModuleStatus(Format("{} {}", StringFromUtf8(title),
                         result.ok ? "执行完成。" : "执行失败。")
                      .Utf8());
  if (result.ok) {
    SaveSuccessfulParameters(action);
  }

  if (refreshEnvironmentList && action != "env-destroy") {
    environmentCacheSynced_ = false;
    environmentListPage_ = 1;
    RefreshEnvironmentList();
  }
}

void MainFrame::OnModuleValidationEvent(const BroSDK::Result &result) {
  if (!sharedLog_ && !moduleResultLog_ && !environmentList_)
    return;

  const std::string payload = result.response.Utf8();
  if (payload.empty())
    return;
  UpdateEnvironmentRuntimeFromSdkEvent(payload);

  const std::string type = ExtractJsonStringField(payload, "type");
  const bool isBrowserInstallEvent =
      type == "browser-install" || type == "browser-install-progress" ||
      type == "browser-install-success" || type == "browser-install-failed";
  if (isBrowserInstallEvent) {
    OnDiagnosticBrowserInstallEvent(payload);
  }

  if (!sharedLog_ && !moduleResultLog_)
    return;

  if (type == "browser-install-progress")
    return;

  const std::string typeSuffix = type.empty() ? std::string{} : " / " + type;
  const std::string logEntry =
      Format("== WebSocket / SDK 推送{} ==\ncode: {}\nok: {}\nmessage: "
             "{}\npayload: 已收到 {} 字节，双击日志项查看完整 JSON。\n",
             StringFromUtf8(typeSuffix), result.code,
             result.ok ? "true" : "false", result.message, payload.size())
          .Utf8();
  AppendSharedLog("SDK 推送", logEntry, payload);
  if (!sharedLog_ && moduleResultLog_) {
    moduleResultLog_->AppendText(std::string_view(logEntry));
    moduleResultLog_->AppendText(std::string_view("\n"));
  }

  if (type == "browser-open-success" || type == "browser-close-success" ||
      type == "sdk-token-update-success" || type == "browser-install-success" ||
      type == "browser-install-failed") {
    SetModuleStatus(Format("收到回调事件：{}", StringFromUtf8(type)).Utf8());
  }
}

void MainFrame::PopulateDefaultModuleRequest() {
  if (!moduleRequestEditor_)
    return;
  if (!TrimUtf8(moduleRequestEditor_->GetValueUtf8()).empty())
    return;
  SetModuleRequestText(BuildPageEnvRequestJson(1, kEnvironmentListPageSize));
}

void MainFrame::SetModuleBusy(bool busy) {
  moduleActionRunning_ = busy;
  for (auto *button : moduleActionButtons_) {
    if (button)
      button->SetEnabled(!busy);
  }
  RequestUiLayoutRefresh();
}

void MainFrame::SetModuleStatus(const std::string &text) {
  if (moduleStatusLabel_) {
    moduleStatusLabel_->SetText(text);
  }
  RequestUiLayoutRefresh();
}

void MainFrame::SetModuleRequestText(const std::string &text) {
  if (moduleRequestEditor_) {
    moduleRequestEditor_->SetValue(std::string_view(text));
  }
}

std::string MainFrame::GetModuleRequestText() const {
  return moduleRequestEditor_ ? moduleRequestEditor_->GetValueUtf8()
                              : std::string{};
}

std::string MainFrame::GetModuleEnvId() const {
  return moduleEnvIdEdit_ ? TrimUtf8(moduleEnvIdEdit_->GetValueUtf8())
                          : std::string{};
}

std::string MainFrame::GetModuleUrl() const {
  return moduleUrlEdit_ ? TrimUtf8(moduleUrlEdit_->GetValueUtf8())
                        : std::string{};
}

std::string MainFrame::GetModuleToken() const {
  return moduleTokenEdit_ ? TrimUtf8(moduleTokenEdit_->GetValueUtf8())
                          : std::string{};
}

void MainFrame::AppendModuleLog(const std::string &text,
                                const std::string &rawJson) {
  AppendCapabilityLog(text, rawJson);
  if (sharedLog_ || !moduleResultLog_)
    return;
  moduleResultLog_->AppendText(std::string_view(text));
  if (!text.empty() && text.back() != '\n') {
    moduleResultLog_->AppendText(std::string_view("\n"));
  }
  moduleResultLog_->AppendText(std::string_view("\n"));
}

void MainFrame::AppendCapabilityLog(const std::string &text,
                                    const std::string &rawJson) {
  AppendSharedLog("能力", text, rawJson);
}

void MainFrame::BindMcpTestControls() {
  if (!uiMgr_)
    return;

  const std::vector<std::pair<std::string, std::string>> actions = {
      {"btnMcpHealth", "health"},
      {"btnMcpInitialize", "initialize"},
      {"btnMcpToolsList", "tools-list"},
      {"btnMcpToolCall", "tool-call"},
      {"btnMcpCloseSession", "close-session"},
  };

  mcpActionButtons_.clear();
  for (const auto &[name, action] : actions) {
    if (auto *button = uiMgr_->FindControl(name)) {
      mcpActionButtons_.push_back(button);
      button->Bind("click", [this, action](const wxui::NotifyEvent &) {
        RunMcpTestAction(action);
      });
    }
  }
  for (const char *name : {"btnMcpTemplate", "btnMcpPreview"}) {
    if (auto *button = uiMgr_->FindControl(name))
      mcpActionButtons_.push_back(button);
  }
  if (auto *browse = uiMgr_->FindControl("btnMcpScriptBrowse")) {
    mcpActionButtons_.push_back(browse);
    browse->Bind("click", [this](const wxui::NotifyEvent &) {
      wxFileDialog dialog(this, FromUtf8String("选择 Python 脚本"),
                          wxString(), wxString(),
                          FromUtf8String("Python scripts (*.py)|*.py|All files (*.*)|*.*"),
                          wxFD_OPEN | wxFD_FILE_MUST_EXIST);
      if (dialog.ShowModal() == wxID_OK && mcpScriptPathEdit_) {
        mcpScriptPathEdit_->SetValue(
            std::string_view(ToUtf8String(dialog.GetPath())));
      }
    });
  }
  if (auto *runScript = uiMgr_->FindControl("btnMcpRunScript")) {
    mcpActionButtons_.push_back(runScript);
    runScript->Bind("click", [this](const wxui::NotifyEvent &) {
      RunMcpScriptAction();
    });
  }
  if (auto *generate = uiMgr_->FindControl("btnMcpGenerateFixture")) {
    mcpActionButtons_.push_back(generate);
    generate->Bind("click", [this](const wxui::NotifyEvent &) {
      GenerateMcpFixtureAction();
    });
  }
  if (auto *runAll = uiMgr_->FindControl("btnMcpRunAll")) {
    mcpActionButtons_.push_back(runAll);
    runAll->Bind("click", [this](const wxui::NotifyEvent &) {
      RunMcpDeterministicSuite("all");
    });
  }
  if (auto *runSelected = uiMgr_->FindControl("btnMcpRunSelectedSuite")) {
    mcpActionButtons_.push_back(runSelected);
    runSelected->Bind("click", [this](const wxui::NotifyEvent &) {
      RunMcpDeterministicSuite(GetMcpSuiteName());
    });
  }
  if (auto *copyReport = uiMgr_->FindControl("btnMcpCopyReport")) {
    mcpActionButtons_.push_back(copyReport);
    copyReport->Bind("click", [this](const wxui::NotifyEvent &) {
      CopyMcpReportToClipboard();
    });
  }
  if (auto *stopRun = uiMgr_->FindControl("btnMcpStopRun")) {
    stopRun->Bind("click", [this](const wxui::NotifyEvent &) {
      StopMcpDeterministicSuite();
    });
  }
  if (auto *openReport = uiMgr_->FindControl("btnMcpOpenReport")) {
    mcpActionButtons_.push_back(openReport);
    openReport->Bind("click", [this](const wxui::NotifyEvent &) {
      OpenMcpReportLocation();
    });
  }
  if (mcpFailedOnlyOption_) {
    mcpFailedOnlyOption_->Bind("click", [this](const wxui::NotifyEvent &) {
      RenderMcpDeterministicRows();
    });
  }

  if (auto *templ = uiMgr_->FindControl("btnMcpTemplate")) {
    templ->Bind("click", [this](const wxui::NotifyEvent &) {
      UpdateMcpToolArgumentTemplate(true);
      UpdateMcpRequestPreview();
    });
  }
  if (auto *preview = uiMgr_->FindControl("btnMcpPreview")) {
    preview->Bind("click", [this](const wxui::NotifyEvent &) {
      UpdateMcpRequestPreview();
    });
  }

  auto bindPreview = [this](const std::string &name) {
    if (auto *control = uiMgr_->FindControl(name)) {
      control->Bind("valuechanged", [this](const wxui::NotifyEvent &) {
        UpdateMcpRequestPreview();
      });
    }
  };
  bindPreview("mcpEnvId");
  bindPreview("mcpSessionId");
  if (mcpManualScopeCombo_) {
    auto onScopeChanged = [this](const wxui::NotifyEvent &) {
      const std::string scope = GetMcpManualScope();
      const auto it = mcpSessionByScope_.find(scope);
      mcpSessionId_ = it == mcpSessionByScope_.end() ? std::string{} : it->second;
      if (mcpSessionIdEdit_)
        mcpSessionIdEdit_->SetValue(std::string_view(mcpSessionId_));
      UpdateMcpRequestPreview();
    };
    mcpManualScopeCombo_->Bind("selchanged", onScopeChanged);
    mcpManualScopeCombo_->Bind("select", onScopeChanged);
  }
  if (mcpArgumentsEditor_) {
    mcpArgumentsEditor_->Bind("valuechanged", [this](const wxui::NotifyEvent &) {
      UpdateMcpRequestPreview();
    });
  }
  if (mcpToolCombo_) {
    auto onToolChanged = [this](const wxui::NotifyEvent &) {
      UpdateMcpToolArgumentTemplate(false);
      UpdateMcpRequestPreview();
    };
    mcpToolCombo_->Bind("selchanged", onToolChanged);
    mcpToolCombo_->Bind("select", onToolChanged);
  }
  if (mcpCaseList_) {
    mcpCaseList_->Bind("itemclick", [this](const wxui::NotifyEvent &) {
      ShowMcpSelectedCaseDetail();
    });
    mcpCaseList_->Bind("itemactivate", [this](const wxui::NotifyEvent &) {
      ShowMcpSelectedCaseDetail();
    });
  }
}

void MainFrame::PopulateMcpTestControls() {
  if (mcpSuiteCombo_) {
    mcpSuiteCombo_->Clear();
    for (const char *suite :
         {"All suites", "Global Management", "Single-Env BrowserOS",
          "Global Lifecycle", "Protocol & HTTP", "Resources & Artifacts",
          "Global Admin (CRUD)", "Concurrency"}) {
      mcpSuiteCombo_->AddItem(std::string_view(suite));
    }
    mcpSuiteCombo_->SetSelection(0);
  }
  if (mcpManualScopeCombo_) {
    mcpManualScopeCombo_->Clear();
    for (const char *scope : {"Single-Env", "Global", "Query Alias"})
      mcpManualScopeCombo_->AddItem(std::string_view(scope));
    mcpManualScopeCombo_->SetSelection(0);
  }
  if (mcpUploadFixtureEdit_ &&
      TrimUtf8(mcpUploadFixtureEdit_->GetValueUtf8()).empty()) {
    const std::filesystem::path defaultUpload =
        std::filesystem::current_path() / "out" / "brostu-mcp-fixtures" /
        "upload-fixture.txt";
    mcpUploadFixtureEdit_->SetValue(
        std::string_view(defaultUpload.generic_string()));
  }
  RenderMcpDeterministicRows();
  if (mcpToolCombo_) {
    mcpToolCombo_->Clear();
    for (const char *tool : McpToolNames())
      mcpToolCombo_->AddItem(std::string_view(tool));
    mcpToolCombo_->SetSelection(2);
  }
  if (mcpEnvIdEdit_ && TrimUtf8(mcpEnvIdEdit_->GetValueUtf8()).empty()) {
    const std::string moduleEnvId = GetModuleEnvId();
    if (!moduleEnvId.empty())
      mcpEnvIdEdit_->SetValue(std::string_view(moduleEnvId));
  }
  if (mcpScriptPathEdit_ &&
      TrimUtf8(mcpScriptPathEdit_->GetValueUtf8()).empty()) {
    const std::string scriptPath = ResolveDefaultMcpScriptPath();
    mcpScriptPathEdit_->SetValue(std::string_view(scriptPath));
  }
  if (mcpScriptArgsEditor_ &&
      TrimUtf8(mcpScriptArgsEditor_->GetValueUtf8()).empty()) {
    mcpScriptArgsEditor_->SetValue(std::string_view(kDefaultMcpScriptArgs));
  }
  UpdateMcpToolArgumentTemplate(false);
  UpdateMcpRequestPreview();
  SetMcpTestStatus("等待输入 envId。");
}

bool MainFrame::UpdateMcpToolListFromResponse(const std::string &responseBody) {
  if (!mcpToolCombo_ || responseBody.empty())
    return false;
  rapidjson::Document doc;
  if (!ParseJsonDocument(responseBody, doc) || !doc.IsObject() ||
      !doc.HasMember("result") || !doc["result"].IsObject()) {
    return false;
  }
  const auto &result = doc["result"];
  if (!result.HasMember("tools") || !result["tools"].IsArray())
    return false;

  const std::string previous = GetMcpToolName();
  std::vector<std::string> names;
  for (const auto &item : result["tools"].GetArray()) {
    if (!item.IsObject() || !item.HasMember("name") ||
        !item["name"].IsString()) {
      continue;
    }
    names.emplace_back(item["name"].GetString(), item["name"].GetStringLength());
  }
  if (names.empty())
    return false;

  mcpToolCombo_->Clear();
  int selection = 0;
  for (std::size_t i = 0; i < names.size(); ++i) {
    mcpToolCombo_->AddItem(std::string_view(names[i]));
    if (names[i] == previous)
      selection = static_cast<int>(i);
  }
  mcpToolCombo_->SetSelection(selection);
  UpdateMcpToolArgumentTemplate(false);
  UpdateMcpRequestPreview();
  return true;
}

void MainFrame::UpdateMcpRequestPreview() {
  if (!mcpRequestEditor_)
    return;
  std::string title;
  std::string method;
  std::string path;
  std::string body;
  std::string sessionId;
  std::string protocolVersion;
  std::string errorMessage;
  if (!BuildMcpRequest("tool-call", &title, &method, &path, &body, &sessionId,
                       &protocolVersion, &errorMessage)) {
    mcpRequestEditor_->SetValue(
        std::string_view("无法生成 tools/call 预览：\n" + errorMessage));
    return;
  }
  mcpRequestEditor_->SetValue(
      std::string_view(BuildMcpHttpPreview(method, path, sessionId, body,
                                           protocolVersion)));
}

void MainFrame::UpdateMcpToolArgumentTemplate(bool force) {
  if (!mcpArgumentsEditor_)
    return;
  const std::string current = TrimUtf8(mcpArgumentsEditor_->GetValueUtf8());
  if (!force && !current.empty() && current != "{}")
    return;
  const std::string toolName = GetMcpToolName();
  mcpArgumentsEditor_->SetValue(
      std::string_view(DefaultMcpToolArguments(toolName)));
}

bool MainFrame::BuildMcpRequest(const std::string &action, std::string *title,
                                std::string *method, std::string *path,
                                std::string *body, std::string *sessionId,
                                std::string *protocolVersion,
                                std::string *errorMessage) const {
  if (title)
    title->clear();
  if (method)
    method->clear();
  if (path)
    path->clear();
  if (body)
    body->clear();
  if (sessionId)
    sessionId->clear();
  if (protocolVersion)
    protocolVersion->clear();
  if (errorMessage)
    errorMessage->clear();

  auto fail = [errorMessage](const std::string &message) {
    if (errorMessage)
      *errorMessage = message;
    return false;
  };

  const std::string scope = GetMcpManualScope();
  const bool globalScope = scope == "global";
  const bool queryAliasScope = scope == "query-alias";
  const std::string envId = GetMcpEnvId();
  if (!globalScope && !IsSafeEnvId(envId))
    return fail("请输入有效的 envId。envId 会按字符串处理，长度不超过 128。");

  const std::string endpoint = globalScope
                                   ? std::string("/sdk/v1/mcp")
                                   : (queryAliasScope
                                          ? "/sdk/v1/mcp?envId=" + envId
                                          : "/sdk/v1/mcp/env/" + envId);
  if (path)
    *path = endpoint;

  const std::string currentSession = GetMcpSessionId();
  auto requireSession = [&]() -> bool {
    const auto sessionIt = mcpSessionByScope_.find(scope);
    const auto protocolIt = mcpProtocolByScope_.find(scope);
    if (currentSession.empty() || sessionIt == mcpSessionByScope_.end() ||
        currentSession != sessionIt->second ||
        protocolIt == mcpProtocolByScope_.end() || protocolIt->second.empty()) {
      return fail("请先在当前 scope 执行 Initialize；Session 必须与协商协议版本成对使用。");
    }
    if (sessionId)
      *sessionId = currentSession;
    if (protocolVersion)
      *protocolVersion = protocolIt->second;
    return true;
  };

  if (action == "health") {
    if (title)
      *title = globalScope ? "MCP / Global Health" : "MCP / Health";
    if (method)
      *method = "GET";
    if (path) {
      if (globalScope)
        *path = "/sdk/v1/mcp/health";
      else
        *path = "/sdk/v1/mcp/env/" + envId + "/health";
    }
    return true;
  }
  if (action == "initialize") {
    if (title)
      *title = "MCP / Initialize";
    if (method)
      *method = "POST";
    if (body)
      *body = BuildMcpInitializeJson();
    return true;
  }
  if (action == "tools-list") {
    if (title)
      *title = "MCP / Tools List";
    if (method)
      *method = "POST";
    if (!requireSession())
      return false;
    if (body)
      *body = BuildMcpToolsListJson();
    return true;
  }
  if (action == "close-session") {
    if (title)
      *title = "MCP / Close Session";
    if (method)
      *method = "DELETE";
    return requireSession();
  }
  if (action == "tool-call") {
    if (title)
      *title = "MCP / Tool Call";
    if (method)
      *method = "POST";
    if (!requireSession())
      return false;
    const std::string toolName = GetMcpToolName();
    if (toolName.empty())
      return fail("请选择 MCP tool。");
    const std::string argumentsText = GetMcpArgumentsText();
    if (argumentsText.size() > kMcpMaxArgumentsBytes)
      return fail("arguments JSON 过大，请控制在 256KB 以内。");
    rapidjson::Document argsDoc;
    const std::string effectiveArguments =
        TrimUtf8(argumentsText).empty() ? "{}" : argumentsText;
    if (!ParseJsonDocument(effectiveArguments, argsDoc) ||
        !argsDoc.IsObject()) {
      return fail("arguments 必须是 JSON 对象。");
    }
    if (body)
      *body = BuildMcpToolCallJson(toolName, argsDoc);
    return true;
  }

  return fail("未知的 MCP 测试动作。");
}

void MainFrame::RunMcpDeterministicSuite(const std::string &suite) {
  if (mcpActionRunning_) {
    SetMcpTestStatus("已有 MCP 请求正在执行，请稍候。");
    return;
  }

  const std::string normalizedSuite = NormalizeMcpSuiteName(suite);
  const std::string envId = GetMcpEnvId();
  const std::uint16_t port = ResolveMcpPort();
  if (port == 0) {
    SetMcpTestStatus("SDK WebAPI 端口为空，请先初始化 BroSDK。");
    return;
  }
  const bool needsEnv = normalizedSuite == "all" ||
                        normalizedSuite == "single" ||
                        normalizedSuite == "global-lifecycle" ||
                        normalizedSuite == "protocol" ||
                        normalizedSuite == "resources" ||
                        normalizedSuite == "concurrency";
  if (needsEnv && !IsSafeEnvId(envId)) {
    SetMcpTestStatus("请输入有效 envId 后再运行确定性测试。");
    return;
  }

  const std::string uploadPath = GetMcpUploadFixturePath();
  std::ostringstream preview;
  preview << "BroSTU MCP deterministic runner\n"
          << "suite: " << normalizedSuite << "\n"
          << "sdkPort: " << port << "\n"
          << "envId: " << (envId.empty() ? "(none)" : envId) << "\n"
          << "uploadFixture: "
          << (uploadPath.empty() ? "(auto)" : uploadPath) << "\n";
  if (mcpRequestEditor_)
    mcpRequestEditor_->SetValue(std::string_view(preview.str()));
  if (mcpResponseEditor_)
    mcpResponseEditor_->SetValue(std::string_view("确定性测试正在执行..."));
  if (mcpCaseDetailEditor_)
    mcpCaseDetailEditor_->SetValue(std::string_view("等待 case 结果..."));

  mcpCaseRows_.clear();
  mcpCaseDetails_.clear();
  mcpDeterministicReportJson_.clear();
  mcpDeterministicReportPath_.clear();
  mcpDeterministicCancel_ = std::make_shared<std::atomic_bool>(false);
  RenderMcpDeterministicRows();
  SetMcpTestBusy(true);
  SetMcpTestStatus("BroSTU MCP 确定性测试正在执行...");
  PersistRuntimeRequest("mcp-deterministic", normalizedSuite,
                        "BroSTU MCP deterministic runner", preview.str());

  auto asyncUiEnabled = asyncUiEnabled_;
  auto cancel = mcpDeterministicCancel_;
  std::thread([this, asyncUiEnabled, port, envId, normalizedSuite, uploadPath,
               cancel] {
    try {
      McpDeterministicRunResult result;
      try {
        result = RunMcpDeterministicSuiteInternal(port, envId, normalizedSuite,
                                                  uploadPath, cancel);
      } catch (const std::exception &ex) {
        result = MakeMcpDetachedWorkerFailedResult(
            normalizedSuite, port,
            std::string("detached worker exception: ") + ex.what());
      } catch (...) {
        result = MakeMcpDetachedWorkerFailedResult(
            normalizedSuite, port, "detached worker exception: unknown");
      }
      CallAfterIfAlive(asyncUiEnabled, [this, normalizedSuite, result] {
        OnMcpDeterministicResult(normalizedSuite, result.ok, result.summary,
                                 result.reportJson, result.reportPath,
                                 result.caseRows, result.caseDetails);
      });
    } catch (const std::exception &ex) {
      try {
        McpDeterministicRunResult result =
            MakeMcpDetachedWorkerFailedResult(
                normalizedSuite, port,
                std::string("detached worker outer exception: ") + ex.what());
        CallAfterIfAlive(asyncUiEnabled, [this, normalizedSuite, result] {
          OnMcpDeterministicResult(normalizedSuite, result.ok, result.summary,
                                   result.reportJson, result.reportPath,
                                   result.caseRows, result.caseDetails);
        });
      } catch (...) {
      }
    } catch (...) {
      try {
        McpDeterministicRunResult result = MakeMcpDetachedWorkerFailedResult(
            normalizedSuite, port, "detached worker outer exception: unknown");
        CallAfterIfAlive(asyncUiEnabled, [this, normalizedSuite, result] {
          OnMcpDeterministicResult(normalizedSuite, result.ok, result.summary,
                                   result.reportJson, result.reportPath,
                                   result.caseRows, result.caseDetails);
        });
      } catch (...) {
      }
    }
  }).detach();
}

void MainFrame::OnMcpDeterministicResult(
    const std::string &suite, bool ok, const std::string &summary,
    const std::string &reportJson, const std::string &reportPath,
    const std::vector<std::vector<std::string>> &caseRows,
    const std::vector<std::string> &caseDetails) {
  SetMcpTestBusy(false);
  mcpDeterministicCancel_.reset();
  mcpCaseRows_ = caseRows;
  mcpCaseDetails_ = caseDetails;
  mcpDeterministicReportJson_ = reportJson;
  mcpDeterministicReportPath_ = reportPath;
  RenderMcpDeterministicRows();
  if (mcpCaseList_ && !mcpCaseRows_.empty()) {
    mcpCaseList_->SelectItem(0, false);
    ShowMcpSelectedCaseDetail();
  }
  if (mcpResponseEditor_) {
    mcpResponseEditor_->SetValue(
        std::string_view(reportJson.empty() ? summary : reportJson));
  }

  BroSDK::Result persisted;
  persisted.ok = ok;
  persisted.code = ok ? 0 : 1;
  persisted.message = StringFromUtf8(summary);
  persisted.response = StringFromUtf8(reportJson);
  PersistRuntimeResult("mcp-deterministic", suite,
                       "BroSTU MCP deterministic runner", reportPath,
                       persisted);
  AppendCapabilityLog(
      Format("== BroSTU MCP deterministic runner ==\nsuite: {}\nok: {}\n{}\n",
             StringFromUtf8(suite), ok ? "true" : "false",
             StringFromUtf8(summary))
          .Utf8(),
      reportJson);
  SetMcpTestStatus(ok ? "BroSTU MCP 确定性测试通过。"
                      : "BroSTU MCP 确定性测试失败。");
}

void MainFrame::RenderMcpDeterministicRows() {
  if (!mcpCaseList_)
    return;
  mcpCaseList_->ClearItems();
  mcpVisibleCaseDetailIndices_.clear();
  if (mcpCaseRows_.empty()) {
    mcpCaseList_->AppendTextItemUtf8(
        {"未运行", "-", "-", "-", "点击 Run All 或 Run Suite 开始"}, 28);
    if (mcpMatrixSummaryLabel_)
      mcpMatrixSummaryLabel_->SetText("P/F/U/S: 0/0/0/0");
    return;
  }
  const bool failedOnly = mcpFailedOnlyOption_ && mcpFailedOnlyOption_->IsSelected();
  int passed = 0;
  int failed = 0;
  int unsupported = 0;
  int skipped = 0;
  for (std::size_t i = 0; i < mcpCaseRows_.size(); ++i) {
    const auto &row = mcpCaseRows_[i];
    const std::string status = row.empty() ? std::string{} : row[0];
    if (status == "passed")
      ++passed;
    else if (status == "failed")
      ++failed;
    else if (status == "unsupported")
      ++unsupported;
    else if (status == "skipped")
      ++skipped;
    if (failedOnly && status != "failed" && status != "unsupported")
      continue;
    mcpCaseList_->AppendTextItemUtf8(row, 28);
    mcpVisibleCaseDetailIndices_.push_back(i);
  }
  if (mcpMatrixSummaryLabel_) {
    mcpMatrixSummaryLabel_->SetText(
        Format("P/F/U/S: {}/{}/{}/{} · {}",
               passed, failed, unsupported, skipped,
               StringFromUtf8(mcpDeterministicReportPath_.empty()
                                  ? std::string("no report")
                                  : mcpDeterministicReportPath_))
            .Utf8());
  }
  RequestUiLayoutRefresh();
}

void MainFrame::ShowMcpSelectedCaseDetail() {
  if (!mcpCaseDetailEditor_)
    return;
  const int selected = mcpCaseList_ ? mcpCaseList_->GetCurSel() : -1;
  if (selected < 0 ||
      selected >= static_cast<int>(mcpVisibleCaseDetailIndices_.size())) {
    mcpCaseDetailEditor_->SetValue(
        std::string_view(mcpDeterministicReportJson_.empty()
                             ? std::string("暂无 case 详情。")
                             : mcpDeterministicReportJson_));
    return;
  }
  const std::size_t detailIndex =
      mcpVisibleCaseDetailIndices_[static_cast<std::size_t>(selected)];
  if (detailIndex >= mcpCaseDetails_.size()) {
    mcpCaseDetailEditor_->SetValue(std::string_view("暂无 case 详情。"));
    return;
  }
  mcpCaseDetailEditor_->SetValue(
      std::string_view(mcpCaseDetails_[detailIndex]));
}

void MainFrame::GenerateMcpFixtureAction() {
  try {
    const McpFixturePaths fixture =
        GenerateMcpFixtureFiles(GetMcpUploadFixturePath());
    if (mcpUploadFixtureEdit_)
      mcpUploadFixtureEdit_->SetValue(
          std::string_view(PathForJson(fixture.upload)));
    std::ostringstream text;
    text << "fixture html: " << PathForJson(fixture.html) << "\n"
         << "fixture url: " << fixture.url << "\n"
         << "upload fixture: " << PathForJson(fixture.upload) << "\n";
    if (mcpCaseDetailEditor_)
      mcpCaseDetailEditor_->SetValue(std::string_view(text.str()));
    if (mcpResponseEditor_)
      mcpResponseEditor_->SetValue(std::string_view(text.str()));
    SetMcpTestStatus("MCP fixture 已生成。");
  } catch (const std::exception &ex) {
    SetMcpTestStatus(std::string("MCP fixture 生成失败：") + ex.what());
  }
}

void MainFrame::CopyMcpReportToClipboard() {
  if (mcpDeterministicReportJson_.empty()) {
    SetMcpTestStatus("暂无可复制的 MCP 确定性测试报告。");
    return;
  }
  if (!wxTheClipboard || !wxTheClipboard->Open()) {
    SetMcpTestStatus("无法打开剪贴板。");
    return;
  }
  wxTheClipboard->SetData(
      new wxTextDataObject(wxui::Utf8ToWxString(mcpDeterministicReportJson_)));
  wxTheClipboard->Flush();
  wxTheClipboard->Close();
  SetMcpTestStatus("MCP 确定性测试报告已复制。");
}

void MainFrame::OpenMcpReportLocation() {
  if (mcpDeterministicReportPath_.empty()) {
    SetMcpTestStatus("暂无 MCP report 可打开。");
    return;
  }
  std::filesystem::path path(mcpDeterministicReportPath_);
  const std::filesystem::path target =
      std::filesystem::exists(path) ? path.parent_path() : path;
  if (target.empty()) {
    SetMcpTestStatus("MCP report 路径无效。");
    return;
  }
  if (!wxLaunchDefaultApplication(wxui::Utf8ToWxString(target.string()))) {
    SetMcpTestStatus("无法打开 MCP report 所在目录。");
    return;
  }
  SetMcpTestStatus("已打开 MCP report 所在目录。");
}

void MainFrame::StopMcpDeterministicSuite() {
  if (!mcpActionRunning_ || !mcpDeterministicCancel_) {
    SetMcpTestStatus("当前没有正在运行的 MCP suite。");
    return;
  }
  mcpDeterministicCancel_->store(true);
  SetMcpTestStatus("已请求停止；当前 case 完成后剩余 case 会跳过。");
}

void MainFrame::RunMcpTestAction(const std::string &action) {
  if (mcpActionRunning_) {
    SetMcpTestStatus("已有 MCP 请求正在执行，请稍候。");
    return;
  }

  std::string title;
  std::string method;
  std::string path;
  std::string body;
  std::string sessionId;
  std::string protocolVersion;
  std::string errorMessage;
  if (!BuildMcpRequest(action, &title, &method, &path, &body, &sessionId,
                       &protocolVersion, &errorMessage)) {
    SetMcpTestStatus(errorMessage);
    if (mcpResponseEditor_)
      mcpResponseEditor_->SetValue(std::string_view(errorMessage));
    AppendCapabilityLog(
        Format("== MCP 参数校验失败 ==\n{}\n", StringFromUtf8(errorMessage))
            .Utf8());
    return;
  }

  if (mcpRequestEditor_) {
    mcpRequestEditor_->SetValue(
        std::string_view(BuildMcpHttpPreview(method, path, sessionId, body,
                                             protocolVersion)));
  }
  if (mcpResponseEditor_)
    mcpResponseEditor_->Clear();

  const std::uint16_t port = ResolveMcpPort();
  SetMcpTestBusy(true);
  SetMcpTestStatus(Format("{} 正在请求 127.0.0.1:{}...",
                          StringFromUtf8(title), port)
                       .Utf8());
  PersistRuntimeRequest("mcp", action, title,
                        BuildMcpHttpPreview(method, path, sessionId, body,
                                            protocolVersion));

  auto asyncUiEnabled = asyncUiEnabled_;
  std::thread([this, asyncUiEnabled, action, title, method, path, body,
               sessionId, protocolVersion, port] {
    McpHttpResult result =
        SendMcpHttp(port, method, path, body, sessionId, protocolVersion);
    std::string responseProtocolVersion =
        HeaderValue(result, "Mcp-Protocol-Version");
    if (action == "initialize" && result.ok) {
      rapidjson::Document initializeEnvelope;
      std::string resultProtocolVersion;
      if (ParseJsonDocument(result.body, initializeEnvelope) &&
          initializeEnvelope.IsObject() &&
          initializeEnvelope.HasMember("result") &&
          initializeEnvelope["result"].IsObject()) {
        resultProtocolVersion = JsonStringMember(
            initializeEnvelope["result"], "protocolVersion");
      }
      if (result.sessionId.empty() || responseProtocolVersion.empty() ||
          resultProtocolVersion != responseProtocolVersion) {
        result.ok = false;
        result.error =
            "initialize 未返回一致的 Session 与协商协议版本，已拒绝继续。";
      } else {
        const McpHttpResult initialized = SendMcpHttp(
            port, "POST", path,
            R"({"jsonrpc":"2.0","method":"notifications/initialized","params":{}})",
            result.sessionId, responseProtocolVersion);
        if (initialized.status != 202 || !initialized.body.empty()) {
          result.ok = false;
          result.status = initialized.status;
          result.error = "notifications/initialized 失败，MCP 会话未激活。";
        }
      }
      if (!result.ok && !result.sessionId.empty() &&
          !responseProtocolVersion.empty()) {
        SendMcpHttp(port, "DELETE", path, {}, result.sessionId,
                    responseProtocolVersion);
      }
    }
    CallAfterIfAlive(asyncUiEnabled,
                     [this, action, title, method, path, body, sessionId,
                      protocolVersion, responseProtocolVersion, result] {
      OnMcpTestResult(action, title, method, path, body, sessionId,
                      protocolVersion, result.ok, result.status, result.body,
                      result.sessionId, responseProtocolVersion, result.error);
    });
  }).detach();
}

void MainFrame::RunMcpScriptAction() {
  if (mcpActionRunning_) {
    SetMcpTestStatus("已有 MCP 请求正在执行，请稍候。");
    return;
  }

  const std::string envId = GetMcpEnvId();
  if (envId.empty()) {
    SetMcpTestStatus("请输入 envId 后再执行脚本。");
    return;
  }
  const std::string scriptPath = GetMcpScriptPath();
  if (scriptPath.empty()) {
    SetMcpTestStatus("请输入或选择 Python 脚本路径。");
    return;
  }
  const std::uint16_t port = ResolveMcpPort();
  if (port == 0) {
    SetMcpTestStatus("SDK WebAPI 端口为空，请先初始化 BroSDK。");
    return;
  }

  const std::string scriptArgs = GetMcpScriptArgumentsText();
  const std::string command =
      BuildMcpScriptCommand(scriptPath, envId, port, GetMcpSessionId(),
                            scriptArgs);
  const std::string mcpUrl = BuildMcpScriptEndpointUrl(port, envId);
  const std::string preview =
      Format("MCP URL: {}\nScript: {}\nInjected: --mcp-url <url> "
             "--bro-env-id <envId>\nArguments:\n{}",
             StringFromUtf8(mcpUrl), StringFromUtf8(scriptPath),
             StringFromUtf8(RedactMcpScriptArgumentsForLog(scriptArgs)))
          .Utf8();
  if (mcpRequestEditor_)
    mcpRequestEditor_->SetValue(std::string_view(preview));
  if (mcpResponseEditor_)
    mcpResponseEditor_->SetValue(std::string_view("脚本执行中..."));

  SetMcpTestBusy(true);
  SetMcpTestStatus("MCP example 脚本正在执行...");
  PersistRuntimeRequest("mcp-script", "run", "MCP example script", preview);

  auto asyncUiEnabled = asyncUiEnabled_;
  std::thread([this, asyncUiEnabled, command, preview] {
    const McpScriptProcessResult result = RunMcpScriptCommand(command);
    CallAfterIfAlive(asyncUiEnabled,
                     [this, preview, result] {
      OnMcpScriptResult(preview, result.exitCode, result.output,
                        result.error);
    });
  }).detach();
}

void MainFrame::OnMcpTestResult(
    const std::string &action, const std::string &title,
    const std::string &method, const std::string &path,
    const std::string &requestBody, const std::string &requestSessionId,
    const std::string &requestProtocolVersion, bool ok, int status,
    const std::string &responseBody, const std::string &responseSessionId,
    const std::string &responseProtocolVersion,
    const std::string &errorMessage) {
  SetMcpTestBusy(false);
  const std::string scope = ScopeFromMcpPath(path);

  if (action == "initialize" && ok && !responseSessionId.empty() &&
      !responseProtocolVersion.empty()) {
    mcpSessionId_ = responseSessionId;
    mcpSessionByScope_[scope] = responseSessionId;
    mcpProtocolByScope_[scope] = responseProtocolVersion;
    if (mcpSessionIdEdit_)
      mcpSessionIdEdit_->SetValue(std::string_view(mcpSessionId_));
  } else if (action == "close-session" && ok) {
    mcpSessionId_.clear();
    mcpSessionByScope_.erase(scope);
    mcpProtocolByScope_.erase(scope);
    if (mcpSessionIdEdit_)
      mcpSessionIdEdit_->SetValue(std::string_view{});
  }
  const bool toolListUpdated =
      action == "tools-list" && ok && UpdateMcpToolListFromResponse(responseBody);

  std::ostringstream response;
  response << "HTTP status: " << status << "\n";
  if (!responseSessionId.empty())
    response << "Mcp-Session-Id: " << responseSessionId << "\n";
  if (!responseProtocolVersion.empty())
    response << "Mcp-Protocol-Version: " << responseProtocolVersion << "\n";
  if (!errorMessage.empty())
    response << "transport error: " << errorMessage << "\n";
  response << "\n";
  if (!responseBody.empty())
    response << PrettyJsonOrRaw(responseBody);
  else if (errorMessage.empty())
    response << "(empty response)";
  if (toolListUpdated)
    response << "\n\n(BroSTU 已按 tools/list 响应刷新 tool 下拉列表)";

  const std::string responseText = response.str();
  if (mcpResponseEditor_)
    mcpResponseEditor_->SetValue(std::string_view(responseText));

  const std::string displayRequest =
      requestBody.empty() ? std::string("-") : PrettyJsonOrRaw(requestBody);

  BroSDK::Result persisted;
  persisted.ok = ok;
  persisted.code = status;
  persisted.message = StringFromUtf8(errorMessage.empty()
                                         ? (ok ? "MCP request succeeded."
                                               : "MCP request failed.")
                                         : errorMessage);
  persisted.response = StringFromUtf8(responseBody);
  PersistRuntimeResult("mcp", action, title,
                       BuildMcpHttpPreview(method, path, requestSessionId,
                                           requestBody,
                                           requestProtocolVersion),
                       persisted);

  AppendCapabilityLog(
      Format("== {} ==\nmethod: {}\npath: {}\nstatus: {}\nok: {}\n"
             "session: {}\nrequest:\n{}\nresponse:\n{}\n",
             StringFromUtf8(title), StringFromUtf8(method),
             StringFromUtf8(path), status, ok ? "true" : "false",
             StringFromUtf8(responseSessionId.empty() ? requestSessionId
                                                      : responseSessionId),
             StringFromUtf8(displayRequest),
             StringFromUtf8(responseText))
          .Utf8(),
      responseBody);

  SetMcpTestStatus(Format("{} {}", StringFromUtf8(title),
                          ok ? "完成。" : "失败。")
                       .Utf8());
  UpdateMcpRequestPreview();
}

void MainFrame::OnMcpScriptResult(const std::string &commandPreview,
                                  int exitCode,
                                  const std::string &output,
                                  const std::string &errorMessage) {
  SetMcpTestBusy(false);

  std::ostringstream response;
  response << "exitCode: " << exitCode << "\n";
  if (!errorMessage.empty())
    response << "error: " << errorMessage << "\n";
  response << "\n";
  response << (output.empty() ? "(no output)" : output);
  const std::string responseText = response.str();
  if (mcpResponseEditor_)
    mcpResponseEditor_->SetValue(std::string_view(responseText));

  BroSDK::Result persisted;
  persisted.ok = exitCode == 0 && errorMessage.empty();
  persisted.code = exitCode;
  persisted.message = StringFromUtf8(
      persisted.ok ? "MCP example script succeeded."
                   : (errorMessage.empty() ? "MCP example script failed."
                                           : errorMessage));
  persisted.response = StringFromUtf8(responseText);
  PersistRuntimeResult("mcp-script", "run", "MCP example script",
                       commandPreview, persisted);

  AppendCapabilityLog(
      Format("== MCP example script ==\nexitCode: {}\nok: {}\n{}\n",
             exitCode, persisted.ok ? "true" : "false",
             StringFromUtf8(responseText))
          .Utf8());
  SetMcpTestStatus(persisted.ok ? "MCP example 脚本执行完成。"
                                : "MCP example 脚本执行失败。");
}

void MainFrame::SetMcpTestBusy(bool busy) {
  mcpActionRunning_ = busy;
  for (auto *button : mcpActionButtons_) {
    if (button)
      button->SetEnabled(!busy);
  }
  RequestUiLayoutRefresh();
}

void MainFrame::SetMcpTestStatus(const std::string &text) {
  if (mcpStatusLabel_)
    mcpStatusLabel_->SetText(text);
  RequestUiLayoutRefresh();
}

std::string MainFrame::GetMcpEnvId() const {
  return mcpEnvIdEdit_ ? TrimUtf8(mcpEnvIdEdit_->GetValueUtf8())
                       : std::string{};
}

std::string MainFrame::GetMcpSessionId() const {
  const std::string typed =
      mcpSessionIdEdit_ ? TrimUtf8(mcpSessionIdEdit_->GetValueUtf8())
                        : std::string{};
  return typed.empty() ? mcpSessionId_ : typed;
}

std::string MainFrame::GetMcpProtocolVersion() const {
  const auto found = mcpProtocolByScope_.find(GetMcpManualScope());
  return found == mcpProtocolByScope_.end() ? std::string{} : found->second;
}

std::string MainFrame::GetMcpManualScope() const {
  return NormalizeMcpManualScope(
      mcpManualScopeCombo_ ? mcpManualScopeCombo_->GetSelectedTextUtf8()
                           : std::string{});
}

std::string MainFrame::GetMcpToolName() const {
  return mcpToolCombo_ ? TrimUtf8(mcpToolCombo_->GetSelectedTextUtf8())
                       : std::string{};
}

std::string MainFrame::GetMcpArgumentsText() const {
  return mcpArgumentsEditor_ ? mcpArgumentsEditor_->GetValueUtf8()
                             : std::string{"{}"};
}

std::string MainFrame::GetMcpSuiteName() const {
  return NormalizeMcpSuiteName(
      mcpSuiteCombo_ ? mcpSuiteCombo_->GetSelectedTextUtf8() : std::string{});
}

std::string MainFrame::GetMcpUploadFixturePath() const {
  return mcpUploadFixtureEdit_ ? TrimUtf8(mcpUploadFixtureEdit_->GetValueUtf8())
                               : std::string{};
}

std::string MainFrame::GetMcpScriptPath() const {
  return mcpScriptPathEdit_ ? TrimUtf8(mcpScriptPathEdit_->GetValueUtf8())
                            : std::string{};
}

std::string MainFrame::GetMcpScriptArgumentsText() const {
  return mcpScriptArgsEditor_ ? mcpScriptArgsEditor_->GetValueUtf8()
                              : std::string{kDefaultMcpScriptArgs};
}

void MainFrame::ApplyPlatformLayoutPolicy() {
  if (xmlFrameNav_) {
    xmlFrameNav_->SetVisible(!kUseNativeMenuBar);
  }
}

void MainFrame::UpdateMainStatus() {
  if (kUseNativeFrameStatusBar) {
    wxui::SetFrameStatusText(this,
                             wxui::Utf8ToWxString(frameSpec_.statusBar.text));
  }
  RefreshClientChromeLayout();
}

void MainFrame::ApplyContentPreferredSize() {
  if (!uiMgr_)
    return;
  if (contentPreferredSizeApplied_ || IsFullScreen() || IsMaximized())
    return;
  if (!frameSpec_.autoSize && frameSpec_.size.x > 0 && frameSpec_.size.y > 0) {
    contentPreferredSizeApplied_ = true;
    return;
  }

  const wxSize preferred = uiMgr_->GetPreferredSize();
  if (preferred.x <= 0 || preferred.y <= 0)
    return;

  const wxSize desiredSize(preferred.x, preferred.y);
  if (GetClientSize() != desiredSize) {
    SetClientSize(desiredSize);
  }
  // Startup window bounds are applied after Show(true), so preferred-size
  // autosizing should not run again and undo the platform work-area size.
  contentPreferredSizeApplied_ = true;
  if (frameSpec_.center) {
    CentreOnScreen();
  }
}

void MainFrame::ApplyLocalization() {
  frameSpec_.title = L(Localization::TextId::AppTitle);
  frameSpec_.statusBar.text = L(Localization::TextId::ReadyStatus);
  SetTitle(wxui::Utf8ToWxString(frameSpec_.title));
  UpdateMainStatus();

  for (auto &menu : frameSpec_.menus) {
    if (menu.name == "features") {
      menu.text = L(Localization::TextId::MenuFeatures);
    } else if (menu.name == "aboutMenu") {
      menu.text = L(Localization::TextId::MenuAbout);
    } else if (menu.name == "languageMenu") {
      menu.text = L(Localization::TextId::MenuLanguage);
    }
    LocalizeMenuItems(menu.items);
  }

  if (!uiMgr_)
    return;
  SetControlText("appTitle", Localization::TextId::AppTitle);
  SetControlText("sectionFeatures", Localization::TextId::MenuFeatures);
  SetControlText("navBasicFeatures", Localization::TextId::MenuBasicFeatures);
  SetControlText("navCapabilityTests",
                 Localization::TextId::MenuCapabilityTests);
  SetControlText("navDiagnostics", Localization::TextId::MenuDiagnostics);
  SetControlText("navNewFeatures", Localization::TextId::MenuNewFeatures);
  SetControlText("navDeveloperTools", Localization::TextId::MenuDeveloperTools);
  SetControlText("sectionLanguage", Localization::TextId::MenuLanguage);
  SetControlText("navLanguageZhCN", Localization::TextId::MenuLanguageZhCN);
  SetControlText("navLanguageZhTW", Localization::TextId::MenuLanguageZhTW);
  SetControlText("navLanguageEnUS", Localization::TextId::MenuLanguageEnUS);
  SetControlText("sectionAbout", Localization::TextId::MenuAbout);
  SetControlText("navAbout", Localization::TextId::MenuAboutItem);
  SetControlText("navThirdParty", Localization::TextId::MenuThirdParty);
  ApplyStaticControlTextLocalization(uiMgr_->GetRoot());
  ApplyTreeTextLocalization(diagnosticsTree_);
  sharedLogController_.ApplyLocalization();

  auto setLanguageSelected = [this](const std::string &name,
                                    Localization::Language language) {
    if (auto *option =
            dynamic_cast<wxui::Option *>(uiMgr_->FindControl(name))) {
      option->SetSelected(Localization::CurrentLanguage() == language);
    }
  };
  setLanguageSelected("navLanguageZhCN", Localization::Language::ZhCN);
  setLanguageSelected("navLanguageZhTW", Localization::Language::ZhTW);
  setLanguageSelected("navLanguageEnUS", Localization::Language::EnUS);
  UpdateEnvironmentInitEcho();
  UpdateNativeLanguageMenuState();
  RequestUiLayoutRefresh();
}

void MainFrame::SetControlText(const std::string &name,
                               Localization::TextId id) {
  if (!uiMgr_)
    return;
  if (auto *ctrl = uiMgr_->FindControl(name)) {
    ctrl->SetText(L(id));
  }
}

void MainFrame::SetLanguage(Localization::Language language) {
  if (Localization::CurrentLanguage() == language)
    return;
  Localization::SetLanguage(language);
  ApplyLocalization();
  BuildNativeSystemMenu();
}

void MainFrame::SelectNavButton(const std::string &tabName) {
  if (navBasicFeatures_) {
    navBasicFeatures_->SetSelected(tabName == "tabBasicFeatures");
  }
  if (navCapabilityTests_) {
    navCapabilityTests_->SetSelected(tabName == "tabCapabilityTests");
  }
  if (navDiagnostics_) {
    navDiagnostics_->SetSelected(tabName == "tabDiagnostics");
  }
  if (navNewFeatures_) {
    navNewFeatures_->SetSelected(tabName == "tabNewFeatures");
  }
  if (navDeveloperTools_) {
    navDeveloperTools_->SetSelected(tabName == "tabDeveloperTools");
  }
  UpdateNativeFeatureMenuState(tabName);
}

void MainFrame::UpdateNativeFeatureMenuState(const std::string &tabName) {
  wxMenuBar *menuBar = GetMenuBar();
  if (!menuBar)
    return;

  for (const auto &[itemName, itemTabName] : FeatureMenuItems()) {
    const auto it = menuIds_.find(itemName);
    if (it == menuIds_.end())
      continue;

    const bool selected = tabName == itemTabName;
    if (wxMenuItem *item = menuBar->FindItem(it->second)) {
      item->Enable(true);
      if (item->IsCheckable()) {
        item->Check(selected);
      }
      item->Enable(!selected);
    }
  }
}

void MainFrame::UpdateNativeLanguageMenuState() {
  wxMenuBar *menuBar = GetMenuBar();
  if (!menuBar)
    return;

  for (const auto &[itemName, language] : LanguageMenuItems()) {
    const auto it = menuIds_.find(itemName);
    if (it == menuIds_.end())
      continue;

    const bool selected = Localization::CurrentLanguage() == language;
    if (wxMenuItem *item = menuBar->FindItem(it->second)) {
      item->Enable(true);
      if (item->IsCheckable()) {
        item->Check(selected);
      }
      item->Enable(!selected);
    }
  }
}

void MainFrame::SelectFeaturePage(const std::string &tabName) {
  if (!mainTabs_)
    return;
  mainTabs_->SelectItem(tabName);
  SelectNavButton(tabName);
  if (tabName == "tabBasicFeatures") {
    RefreshEnvironmentList();
  }
  RequestUiLayoutRefresh();
}

std::string MainFrame::BuildEnvironmentListRequestJson(int page,
                                                       int pageSize) const {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  AddStringMember(doc, "customerId", "", allocator);
  rapidjson::Value envIds(rapidjson::kArrayType);
  const std::string envId = TrimUtf8(environmentListSearchEnvId_);
  if (!envId.empty()) {
    envIds.PushBack(
        rapidjson::Value(envId.c_str(),
                         static_cast<rapidjson::SizeType>(envId.size()),
                         allocator),
        allocator);
  }
  doc.AddMember("envIds", envIds, allocator);
  doc.AddMember("pageIndex", page, allocator);
  doc.AddMember("page", page, allocator);
  doc.AddMember("pageSize", pageSize, allocator);
  return JsonToString(doc, true);
}

void MainFrame::UpdateEnvironmentInitEcho() {
  if (environmentInitEchoLabel_) {
    environmentInitEchoLabel_->SetText(BuildEnvironmentInitEchoText());
  }
}

void MainFrame::OpenWorkDir() {
  const BroSDK::SDKInit init = Config::Get().GetSDKInit();
  const dispatch::path::Path workDir = init.workDir.lexically_normal();
  if (workDir.empty()) {
    const std::string message = "workDir 为空，无法打开目录。";
    if (environmentListStatus_) {
      environmentListStatus_->SetText(message);
    }
    AppendSharedLog("workDir", message, {}, JsonLogLevel::Warn);
    return;
  }

  if (!dispatch::path::IsDirectory(workDir) &&
      !dispatch::path::CreateDirectories(workDir)) {
    const std::string message =
        Format("创建 workDir 目录失败：{}", Config::PathToString(workDir))
            .Utf8();
    if (environmentListStatus_) {
      environmentListStatus_->SetText(message);
    }
    AppendSharedLog("workDir", message, {}, JsonLogLevel::Warn);
    return;
  }

  const String workDirText = Config::PathToString(workDir);
  if (!wxLaunchDefaultApplication(workDirText.Wx())) {
    const std::string message =
        Format("打开 workDir 目录失败：{}", workDirText).Utf8();
    if (environmentListStatus_) {
      environmentListStatus_->SetText(message);
    }
    AppendSharedLog("workDir", message, {}, JsonLogLevel::Warn);
    return;
  }

  const std::string message = Format("已打开 workDir：{}", workDirText).Utf8();
  if (environmentListStatus_) {
    environmentListStatus_->SetText(message);
  }
  AppendSharedLog("workDir", message);
}

void MainFrame::ShowUserSigRefreshDialog() {
  if (userSigRefreshRunning_) {
    const std::string message = "userSig 正在刷新，请稍候。";
    if (environmentListStatus_) {
      environmentListStatus_->SetText(message);
    }
    AppendSharedLog("Token / UpdateToken", message, {}, JsonLogLevel::Warn);
    return;
  }
  if (!BroSDK::Get().IsInitialized()) {
    const std::string message = "SDK 尚未初始化，无法刷新 userSig。";
    if (environmentListStatus_) {
      environmentListStatus_->SetText(message);
    }
    AppendSharedLog("Token / UpdateToken", message, {}, JsonLogLevel::Warn);
    RequestUiLayoutRefresh();
    return;
  }

  UserSigRefreshDialog dialog(this, kDefaultRefreshUserSig);
  if (dialog.ShowModal() != wxID_OK) {
    return;
  }

  RunUserSigRefresh(PrettyJsonOrRaw(dialog.requestJson()));
}

void MainFrame::RunUserSigRefresh(const std::string &request) {
  if (userSigRefreshRunning_) {
    return;
  }
  std::string errorMessage;
  if (!ValidateJsonPayload(request, &errorMessage)) {
    if (environmentListStatus_) {
      environmentListStatus_->SetText(errorMessage);
    }
    AppendSharedLog("Token / UpdateToken",
                    Format("== userSig 刷新参数失败 ==\n{}\n",
                           StringFromUtf8(errorMessage))
                        .Utf8(),
                    request, JsonLogLevel::Warn);
    RequestUiLayoutRefresh();
    return;
  }

  SetUserSigRefreshBusy(true);
  if (environmentListStatus_) {
    environmentListStatus_->SetText("正在调用 sdk_token_update 刷新 userSig...");
  }
  AppendSharedLog("Token / UpdateToken",
                  "== userSig 刷新 ==\n正在调用 sdk_token_update...\n",
                  request);
  PersistRuntimeRequest("basic", "token-update", "Token / UpdateToken",
                        request);

  auto asyncUiEnabled = asyncUiEnabled_;
  std::thread([this, asyncUiEnabled, request] {
    BroSDK::Result result;
    const bool called = BroSDK::Get().UpdateToken(request, &result);
    if (!called && result.message.empty()) {
      result.ok = false;
      result.message = "BroSDK 调用失败。";
    }
    CallAfterIfAlive(asyncUiEnabled, [this, request, result] {
      OnUserSigRefreshResult(request, result);
    });
  }).detach();
}

void MainFrame::OnUserSigRefreshResult(const std::string &request,
                                       const BroSDK::Result &result) {
  SetUserSigRefreshBusy(false);

  const std::string response = result.response.Utf8();
  const std::string displayResponse =
      response.empty() ? result.message.Utf8() : response;
  AppendSharedLog(
      "Token / UpdateToken",
      Format("== userSig 刷新结果 ==\ncode: {}\nok: {}\nmessage: "
             "{}\nrequest:\n{}\nresponse:\n{}\n",
             result.code, result.ok ? "true" : "false", result.message,
             StringFromUtf8(request.empty() ? "-" : request),
             StringFromUtf8(displayResponse.empty() ? "-" : displayResponse))
          .Utf8(),
      response, result.ok ? JsonLogLevel::Success : JsonLogLevel::Error);
  PersistRuntimeResult("basic", "token-update", "Token / UpdateToken",
                       request, result);

  if (environmentListStatus_) {
    environmentListStatus_->SetText(result.ok ? "userSig 刷新请求已受理。"
                                              : "userSig 刷新调用失败。");
  }

  if (result.ok) {
    rapidjson::Document doc;
    if (ParseJsonDocument(request, doc) && doc.IsObject()) {
      const auto it = doc.FindMember("userSig");
      if (it != doc.MemberEnd() && it->value.IsString()) {
        const std::string userSig(it->value.GetString(),
                                  it->value.GetStringLength());
        BroSDK::SDKInit init = Config::Get().GetSDKInit();
        init.userSig = StringFromUtf8(userSig);
        Config::Get().SetSDKInit(init);
        if (moduleTokenEdit_) {
          moduleTokenEdit_->SetValue(std::string_view(userSig));
        }
        String saveError;
        if (!Config::Get().Save(init, &saveError)) {
          AppendSharedLog("配置",
                          Format("== userSig 保存失败 ==\n{}\n", saveError)
                              .Utf8(),
                          {}, JsonLogLevel::Warn);
        }
      }
    }
  }

  RequestUiLayoutRefresh();
}

void MainFrame::SetUserSigRefreshBusy(bool busy) {
  userSigRefreshRunning_ = busy;
  if (userSigRefreshButton_) {
    userSigRefreshButton_->SetEnabled(!busy);
  }
  RequestUiLayoutRefresh();
}

void MainFrame::RememberCreatedEnvironment(const std::string &request,
                                           const BroSDK::Result &result) {
  if (!result.ok)
    return;

  const std::string response = result.response.Utf8();
  std::string envId = ExtractEnvIdFromJson(response);
  if (envId.empty()) {
    envId = ExtractEnvIdFromJson(result.message.Utf8());
  }
  if (envId.empty())
    return;

  const std::string environmentJson =
      BuildCreatedEnvironmentJson(envId, request, response);
  rapidjson::Document doc;
  if (ParseJsonDocument(environmentJson, doc) && doc.IsObject()) {
    EnvironmentRow row = BuildEnvironmentRow(doc);
    if (row.envId.empty())
      row.envId = envId;
    if (row.rawJson.empty())
      row.rawJson = environmentJson;
    PersistEnvironmentRows({row}, "CreateEnv");
  }

  AppDatabase::Get().TouchEnvironmentOperation(envId);
  PromoteEnvironmentRow(envId);
}

void MainFrame::ShowSdkInitEchoDialog() {
  UpdateEnvironmentInitEcho();
  SdkInitEchoDialog dialog(this, BuildEnvironmentInitEchoText(),
                           BuildEnvironmentInitEchoJsonText());
  dialog.ShowModal();
}

void MainFrame::ShowSdkInfoEchoDialog() {
  SdkInfoEchoDialog dialog(this);
  dialog.ShowModal();
}

void MainFrame::ShowSdkBrowserInfoEchoDialog() {
  SdkBrowserInfoEchoDialog dialog(this);
  dialog.ShowModal();
}

void MainFrame::ShowBrowserInstallDialog() {
  SyncDiagnosticBrowserInstallInstalledCores();
  BrowserInstallDialog dialog(this);
  dialog.ShowModal();
}

void MainFrame::ShowBrowserInstallCacheCleanupDialog() {
  if (browserInstallCacheCleanupActionRunning_) {
    AppendDiagnosticLog(
        "== BrowserCacheCleanup ==\n已有安装缓存清理正在执行，请稍候。");
    return;
  }
  if (!BroSDK::Get().IsInitialized()) {
    const std::string message = "SDK 尚未初始化，无法清理安装缓存。";
    if (environmentListStatus_) {
      environmentListStatus_->SetText(message);
    }
    if (diagnosticStatusLabel_) {
      diagnosticStatusLabel_->SetText(message);
    }
    AppendDiagnosticLog("== BrowserCacheCleanup ==\n" + message);
    RequestUiLayoutRefresh();
    return;
  }

  SyncDiagnosticBrowserInstallInstalledCores();
  BrowserInstallCacheCleanupDialog dialog(this);
  dialog.ShowModal();
}

void MainFrame::ShowEnvironmentCreateDialog() {
  if (diagnosticEnvironmentActionRunning_) {
    AppendDiagnosticLog("== 环境创建 ==\n已有环境操作正在执行，请稍候。");
    return;
  }
  if (!BroSDK::Get().IsInitialized()) {
    const std::string message = "SDK 尚未初始化，无法创建环境。";
    if (environmentListStatus_) {
      environmentListStatus_->SetText(message);
    }
    if (diagnosticStatusLabel_) {
      diagnosticStatusLabel_->SetText(message);
    }
    AppendDiagnosticLog("== 环境创建 ==\n" + message);
    RequestUiLayoutRefresh();
    return;
  }

  EnvironmentCreateDialog dialog(this,
                                 BuildDiagnosticCreateRequestJsonFromControls());
  if (dialog.ShowModal() != wxID_OK) {
    return;
  }

  const std::string request = PrettyJsonOrRaw(dialog.requestJson());
  ApplyEnvCreateRequestJsonToUi(uiMgr_, request);
  RunDiagnosticEnvironmentPreparedAction(
      "diag-env-create", "Environment / CreateEnv", request, true);
}

void MainFrame::ShowEnvironmentCleanupDialog() {
  if (diagnosticEnvironmentActionRunning_) {
    AppendDiagnosticLog("== 环境清理 ==\n已有环境操作正在执行，请稍候。");
    return;
  }
  if (!BroSDK::Get().IsInitialized()) {
    const std::string message = "SDK 尚未初始化，无法清理环境缓存。";
    if (environmentListStatus_) {
      environmentListStatus_->SetText(message);
    }
    if (diagnosticStatusLabel_) {
      diagnosticStatusLabel_->SetText(message);
    }
    AppendDiagnosticLog("== 环境清理 ==\n" + message);
    RequestUiLayoutRefresh();
    return;
  }

  EnvironmentParameterValues values;
  const int rowIndex = environmentList_ ? environmentList_->GetCurSel() : -1;
  if (rowIndex >= 0 &&
      rowIndex < static_cast<int>(environmentListRows_.size())) {
    const auto &row = environmentListRows_[static_cast<std::size_t>(rowIndex)];
    auto field = [&row](std::size_t index) -> std::string {
      if (index >= row.size()) {
        return {};
      }
      return row[index] == "-" ? std::string{} : row[index];
    };
    values.envId = field(kEnvironmentListColumnEnvId);
    values.name = field(kEnvironmentListColumnName);
    values.status = field(kEnvironmentListHiddenStatusColumn);
    values.updatedAt = field(kEnvironmentListHiddenUpdatedAtColumn);
  }
  if (!IsSafeEnvId(values.envId)) {
    values.envId = TrimUtf8(environmentSearchEnvIdEdit_
                                ? environmentSearchEnvIdEdit_->GetValueUtf8()
                                : std::string{});
  }
  if (!IsSafeEnvId(values.envId)) {
    const std::string message = "请先选中一个环境，或在底部输入有效的环境 ID。";
    if (environmentListStatus_) {
      environmentListStatus_->SetText(message);
    }
    if (diagnosticStatusLabel_) {
      diagnosticStatusLabel_->SetText(message);
    }
    AppendDiagnosticLog("== 环境清理 ==\n" + message);
    RequestUiLayoutRefresh();
    return;
  }

  SetEditValueUtf8(uiMgr_, "diagEnvCommandId", values.envId);
  UpdateDiagnosticEnvironmentOperationJson();
  values.dialogTitle =
      LocalizedCopy("清理环境缓存", "清理環境快取", "Cleanup Environment Cache");
  values.dialogHint = LocalizedCopy(
      "确认后调用 BrowserCleanup 清理该 envId 的 userdatadir 缓存；运行中的环境会返回 busy。",
      "確認後呼叫 BrowserCleanup 清理該 envId 的 userdatadir 快取；執行中的環境會返回 busy。",
      "BrowserCleanup removes userdatadir cache for this envId; running "
      "environments return busy.");
  values.statusText = LocalizedCopy(
      "清理只删除指定环境的 userdatadir 缓存，不销毁环境记录。",
      "清理只刪除指定環境的 userdatadir 快取，不銷毀環境記錄。",
      "Cleanup only deletes userdatadir cache and does not destroy the "
      "environment record.");
  values.applyText = LocalizedCopy("清理", "清理", "Cleanup");
  values.jsonLabel = "BrowserCleanup JSON";
  values.hideUrl = true;
  values.requestJson =
      PrettyJsonOrRaw(BuildBrowserCleanupRequestJson(values.envId));

  EnvironmentParameterDialog dialog(this, std::move(values));
  if (dialog.ShowModal() != wxID_OK) {
    return;
  }

  const auto &edited = dialog.values();
  std::string request = edited.requestJson;
  std::string errorMessage;
  if (!PatchEnvironmentPayloadEnvId("diag-env-cleanup", edited.envId, &request,
                                    &errorMessage) ||
      !ValidateJsonPayload(request, &errorMessage)) {
    if (diagnosticStatusLabel_) {
      diagnosticStatusLabel_->SetText(errorMessage);
    }
    AppendDiagnosticLog(Format("== 环境清理参数失败 ==\n{}\n",
                               StringFromUtf8(errorMessage))
                            .Utf8());
    RequestUiLayoutRefresh();
    return;
  }

  request = PrettyJsonOrRaw(request);
  RunDiagnosticEnvironmentPreparedAction("diag-env-cleanup",
                                         "Environment / BrowserCleanup",
                                         request, false);
}

void MainFrame::RefreshEnvironmentList() {
  if (!environmentList_)
    return;
  UpdateEnvironmentInitEcho();

  auto setStatus = [this](const std::string &text) {
    if (environmentListStatus_) {
      environmentListStatus_->SetText(text);
    }
  };
  auto updatePagination = [this] {
    if (environmentListPageInfo_) {
      environmentListPageInfo_->SetText(
          Format("第 {} / {} 页 · 共 {} 条 · 每页 {} 条", environmentListPage_,
                 environmentListTotalPages_, environmentListTotalCount_,
                 environmentListPageSize_)
              .Utf8());
    }
    if (prevEnvironmentPageButton_) {
      prevEnvironmentPageButton_->SetEnabled(environmentListPage_ > 1);
    }
    if (nextEnvironmentPageButton_) {
      nextEnvironmentPageButton_->SetEnabled(environmentListPage_ <
                                             environmentListTotalPages_);
    }
  };

  if (environmentListLoading_) {
    setStatus("正在读取已创建的浏览器环境，请稍候...");
    updatePagination();
    RequestUiLayoutRefresh();
    return;
  }

  environmentList_->ClearItems();
  environmentListRows_.clear();
  environmentListRawJsonRows_.clear();
  const std::string requestedSearchEnvId =
      TrimUtf8(environmentListSearchEnvId_);
  setStatus(requestedSearchEnvId.empty()
                ? "正在读取已创建的浏览器环境..."
                : Format("正在定位环境 ID：{}...",
                         StringFromUtf8(requestedSearchEnvId))
                      .Utf8());
  updatePagination();

  if (!BroSDK::Get().IsInitialized()) {
    environmentList_->AppendTextItemUtf8({"SDK 未初始化",
                                          "请先完成 BroSDK 初始化", "-", "-",
                                          "-", "-", "-", "-", "-", "-", "-",
                                          "-"},
                                         30);
    setStatus("SDK 尚未初始化，无法读取环境列表。");
    environmentListPage_ = 1;
    environmentListTotalPages_ = 1;
    environmentListTotalCount_ = 0;
    environmentListPageSize_ = kEnvironmentListPageSize;
    updatePagination();
    RequestUiLayoutRefresh();
    return;
  }

  const int requestedPage = environmentListPage_;
  const std::string request =
      BuildEnvironmentListRequestJson(requestedPage, kEnvironmentListPageSize);
  PersistRuntimeRequest("environment-list", "env-page", "Environment / PageEnv",
                        request);
  environmentListLoading_ = true;
  auto asyncUiEnabled = asyncUiEnabled_;
  std::thread([this, asyncUiEnabled, requestedPage, requestedSearchEnvId,
               request] {
    BroSDK::Result result;
    const bool called = BroSDK::Get().PageEnv(request, &result);
    if (!called && result.message.empty()) {
      result.ok = false;
      result.message = "读取环境列表失败。";
    }
    CallAfterIfAlive(asyncUiEnabled,
                     [this, requestedPage, requestedSearchEnvId, request,
                      result] {
      environmentListLoading_ = false;
      OnEnvironmentListResult(requestedPage, requestedSearchEnvId, request,
                              result);
    });
  }).detach();
  RequestUiLayoutRefresh();
}

void MainFrame::OnEnvironmentListResult(int requestedPage,
                                        const std::string &requestedSearchEnvId,
                                        const std::string &request,
                                        const BroSDK::Result &result) {
  PersistRuntimeResult("environment-list", "env-page", "Environment / PageEnv",
                       request, result);
  if (!environmentList_)
    return;
  if (requestedSearchEnvId != TrimUtf8(environmentListSearchEnvId_)) {
    RefreshEnvironmentList();
    RequestUiLayoutRefresh();
    return;
  }
  const bool searchActive = !requestedSearchEnvId.empty();

  auto setStatus = [this](const std::string &text) {
    if (environmentListStatus_) {
      environmentListStatus_->SetText(text);
    }
  };
  auto updatePagination = [this] {
    if (environmentListPageInfo_) {
      environmentListPageInfo_->SetText(
          Format("第 {} / {} 页 · 共 {} 条 · 每页 {} 条", environmentListPage_,
                 environmentListTotalPages_, environmentListTotalCount_,
                 environmentListPageSize_)
              .Utf8());
    }
    if (prevEnvironmentPageButton_) {
      prevEnvironmentPageButton_->SetEnabled(environmentListPage_ > 1);
    }
    if (nextEnvironmentPageButton_) {
      nextEnvironmentPageButton_->SetEnabled(environmentListPage_ <
                                             environmentListTotalPages_);
    }
  };

  environmentList_->ClearItems();
  environmentListRows_.clear();
  environmentListRawJsonRows_.clear();

  if (!result.ok) {
    const std::string message =
        result.message.empty() ? "读取环境列表失败。" : result.message.Utf8();
    environmentList_->AppendTextItemUtf8({"读取失败", NonEmptyOrDash(message),
                                          "-", "-", "-", "-", "-", "-", "-",
                                          "-", "-", "-"},
                                         30);
    setStatus(message);
    updatePagination();
    RequestUiLayoutRefresh();
    return;
  }

  auto page = ParseEnvironmentPage(result.response);
  MarkChangedEnvironmentRowsFromBackend(page.rows);
  PersistEnvironmentRows(page.rows, "PageEnv");
  if (!searchActive) {
    SyncEnvironmentCacheWithOnline(false, false);
  }
  const int responseCurrentPage =
      std::max(1, page.hasCurrentPage ? page.currentPage : requestedPage);
  environmentListPage_ = responseCurrentPage;

  // Use the page size reported by the server, fall back to client constant.
  const int effectivePageSize =
      page.pageSize > 0 ? page.pageSize : kEnvironmentListPageSize;
  environmentListPageSize_ = effectivePageSize;

  // When the server returns more rows than one page it has not applied
  // server-side pagination — treat the full returned array as the dataset
  // and paginate client-side.  Otherwise trust server-side pagination.
  const bool clientSidePaging =
      static_cast<int>(page.rows.size()) > effectivePageSize;

  if (!searchActive) {
    if (requestedPage == 1) {
      PrependRecentOperatedRows(page.rows, effectivePageSize,
                                !clientSidePaging);
    }
    SortEnvironmentRowsByOperationTime(
        page.rows, AppDatabase::Get().GetEnvironmentOperationTimes());
  }

  if (page.hasTotal && !clientSidePaging) {
    environmentListTotalCount_ = page.total;
    environmentListTotalPages_ =
        std::max(1, (environmentListTotalCount_ + effectivePageSize - 1) /
                        effectivePageSize);
    const int clampedPage =
        std::clamp(environmentListPage_, 1, environmentListTotalPages_);
    if (clampedPage != environmentListPage_) {
      environmentListPage_ = clampedPage;
      RefreshEnvironmentList();
      return;
    }
  } else if (clientSidePaging) {
    // Server returned all rows at once; derive totals from the full list.
    const int fullCount =
        page.hasTotal ? std::max(page.total, static_cast<int>(page.rows.size()))
                      : static_cast<int>(page.rows.size());
    environmentListTotalCount_ = fullCount;
    environmentListTotalPages_ =
        std::max(1, (fullCount + effectivePageSize - 1) / effectivePageSize);
    environmentListPage_ =
        std::clamp(requestedPage, 1, environmentListTotalPages_);
  } else {
    if (page.rows.empty() && requestedPage > 1) {
      environmentListPage_ = requestedPage - 1;
      RefreshEnvironmentList();
      return;
    }
    const bool hasNextUnknownPage =
        page.rows.size() >= static_cast<std::size_t>(effectivePageSize);
    environmentListTotalCount_ =
        (environmentListPage_ - 1) * effectivePageSize +
        static_cast<int>(page.rows.size());
    environmentListTotalPages_ =
        std::max(environmentListPage_,
                 environmentListPage_ + (hasNextUnknownPage ? 1 : 0));
  }

  if (page.rows.empty()) {
    if (searchActive) {
      environmentList_->AppendTextItemUtf8({"未找到环境", requestedSearchEnvId,
                                            "-", "-", "-", "-", "-", "-", "-",
                                            "-", "-", "-"},
                                           30);
      setStatus(
          Format("未找到环境 ID：{}", StringFromUtf8(requestedSearchEnvId))
              .Utf8());
    } else {
      environmentList_->AppendTextItemUtf8({"暂无环境",
                                            "当前没有已创建的浏览器环境", "-",
                                            "-", "-", "-", "-", "-", "-", "-",
                                            "-"},
                                           30);
      setStatus("当前没有已创建的浏览器环境。");
    }
  } else {
    // For client-side paging, offset into the full returned array;
    // for server-side paging, start from index 0 (server already sliced).
    const std::size_t startIndex =
        clientSidePaging ? static_cast<std::size_t>((environmentListPage_ - 1) *
                                                    effectivePageSize)
                         : 0;
    const std::size_t endIndex =
        std::min(startIndex + static_cast<std::size_t>(effectivePageSize),
                 page.rows.size());
    const std::size_t visibleCount =
        startIndex < endIndex ? endIndex - startIndex : 0;
    int matchedRow = -1;
    for (std::size_t index = startIndex; index < endIndex; ++index) {
      const auto &row = page.rows[index];
      if (searchActive && matchedRow < 0 && row.envId == requestedSearchEnvId) {
        matchedRow = static_cast<int>(environmentListRows_.size());
      }
      environmentListRows_.push_back(
          {row.envId, row.name, row.kernel, row.kernelVersion, row.topic,
           row.proxy, row.bridgeProxy, row.customer, row.serial, row.status,
           row.updatedAt});
      environmentListRawJsonRows_.push_back(row.rawJson);
    }
    RenderEnvironmentListRows();
    if (searchActive) {
      if (matchedRow >= 0) {
        environmentList_->SelectItem(matchedRow, false);
        setStatus(
            Format("已定位环境 ID：{}", StringFromUtf8(requestedSearchEnvId))
                .Utf8());
      } else {
        setStatus(Format("已返回搜索结果，但未匹配环境 ID：{}",
                         StringFromUtf8(requestedSearchEnvId))
                      .Utf8());
      }
    } else {
      setStatus(Format("已加载第 {} 页，共 {} 页，本页 {} 个浏览器环境。",
                       environmentListPage_, environmentListTotalPages_,
                       visibleCount)
                    .Utf8());
    }
  }
  updatePagination();

  RequestUiLayoutRefresh();
}

void MainFrame::SyncEnvironmentCacheWithOnline(bool force,
                                               bool userInitiated) {
  if (IsShutdownRequested()) {
    return;
  }
  if ((!force && environmentCacheSynced_) || environmentCacheSyncRunning_) {
    return;
  }
  if (!BroSDK::Get().IsInitialized()) {
    if (userInitiated && environmentListStatus_) {
      environmentListStatus_->SetText("SDK 尚未初始化，无法同步环境缓存。");
    }
    RequestUiLayoutRefresh();
    return;
  }

  if (userInitiated && environmentListStatus_) {
    environmentListStatus_->SetText("正在同步线上环境并清理本地缓存...");
  }
  if (environmentSyncButton_) {
    environmentSyncButton_->SetEnabled(false);
  }
  RequestUiLayoutRefresh();

  environmentCacheSyncRunning_ = true;
  JoinEnvironmentCacheSyncThread();
  auto asyncUiEnabled = asyncUiEnabled_;
  environmentCacheSyncThread_ = std::thread([this, asyncUiEnabled, userInitiated] {
    std::unordered_set<std::string> onlineEnvIds;
    int requestedPage = 1;
    int total = -1;
    int effectivePageSize = kEnvironmentCacheSyncPageSize;
    bool sawTotal = false;
    bool complete = false;
    bool failed = false;
    std::string failureMessage;
    std::vector<EnvironmentRow> rowsToPersist;

    for (int guard = 0; guard < kEnvironmentCacheSyncMaxPages; ++guard) {
      if (IsShutdownRequested()) {
        return;
      }
      const std::string request =
          BuildPageEnvRequestJson(requestedPage, kEnvironmentCacheSyncPageSize);
      BroSDK::Result result;
      const bool called = BroSDK::Get().PageEnv(request, &result);
      if (!called || !result.ok) {
        failed = true;
        failureMessage =
            result.message.empty() ? "同步环境缓存失败。" : result.message.Utf8();
        break;
      }

      const auto page = ParseEnvironmentPage(result.response);
      if (!page.hasTotal) {
        if (requestedPage == 1 && page.rows.empty() &&
            (page.hasEnvironmentArray || page.hasEmptyPagePayload)) {
          // A new appId can return no env rows and no pagination metadata.
          total = 0;
          sawTotal = true;
          complete = true;
          break;
        }
        failed = true;
        failureMessage = "同步环境缓存失败：PageEnv 响应缺少 total，已跳过本地清理。";
        break;
      }
      if (page.total > 0 && page.rows.empty()) {
        failed = true;
        failureMessage =
            "同步环境缓存失败：PageEnv 响应没有返回环境列表，已跳过本地清理。";
        break;
      }
      sawTotal = true;
      for (const auto &row : page.rows) {
        if (row.envId.empty()) {
          failed = true;
          failureMessage =
              "同步环境缓存失败：PageEnv 响应存在空 envId，已跳过本地清理。";
          break;
        }
        onlineEnvIds.insert(row.envId);
      }
      if (failed) {
        break;
      }
      rowsToPersist.insert(rowsToPersist.end(), page.rows.begin(),
                           page.rows.end());

      effectivePageSize = page.pageSize > 0 ? page.pageSize
                                            : kEnvironmentCacheSyncPageSize;
      total = page.total;
      const int totalPages =
          std::max(1, (total + effectivePageSize - 1) / effectivePageSize);
      if (requestedPage >= totalPages) {
        complete = true;
        break;
      }

      ++requestedPage;
    }

    if (!failed && (!complete || !sawTotal)) {
      failed = true;
      failureMessage = "同步环境缓存失败：分页数量超过安全上限。";
    }
    if (!failed && total >= 0 &&
        onlineEnvIds.size() < static_cast<std::size_t>(total)) {
      failed = true;
      failureMessage = "同步环境缓存失败：PageEnv 返回数量少于 total，已跳过本地清理。";
    }

    int removed = 0;
    std::size_t changed = 0;
    std::string pruneError;
    if (!failed && !IsShutdownRequested()) {
      changed = MarkChangedEnvironmentRowsFromBackend(rowsToPersist);
      PersistEnvironmentRows(rowsToPersist, "PageEnv");
      removed = AppDatabase::Get().PruneEnvironmentsNotIn(onlineEnvIds,
                                                          &pruneError);
      if (removed < 0) {
        failed = true;
        failureMessage = pruneError.empty() ? "清理本地环境缓存失败。"
                                            : pruneError;
      } else {
        PersistRuntimeRequest("environment-list", "env-cache-sync",
                              "Environment / CacheSync", "{}");
      }
    }

    if (IsShutdownRequested() || !asyncUiEnabled || !asyncUiEnabled->load()) {
      return;
    }
    CallAfterIfAlive(asyncUiEnabled,
                     [this, failed, failureMessage, removed, changed, total,
                      userInitiated] {
      environmentCacheSyncRunning_ = false;
      if (environmentSyncButton_) {
        environmentSyncButton_->SetEnabled(true);
      }
      if (!failed) {
        environmentCacheSynced_ = true;
        const std::string doneMessage =
            Format("环境缓存已同步：线上 {} 条，差异置顶 {} 条，移除本地过期缓存 {} 条。",
                   total < 0 ? 0 : total, changed, removed)
                .Utf8();
        if (userInitiated && environmentListStatus_) {
          environmentListStatus_->SetText(doneMessage);
        }
        AppendSharedLog("环境缓存", doneMessage);
        if (userInitiated) {
          if (!environmentListLoading_) {
            RefreshEnvironmentList();
          }
        } else if (removed > 0 || changed > 0) {
          if (!environmentListLoading_ && environmentListSearchEnvId_.empty()) {
            RefreshEnvironmentList();
          }
        }
      } else if (!failureMessage.empty()) {
        if (userInitiated && environmentListStatus_) {
          environmentListStatus_->SetText(failureMessage);
        }
        AppendSharedLog("环境缓存", failureMessage, {}, JsonLogLevel::Warn);
      }
      RequestUiLayoutRefresh();
    });
  });
}

void MainFrame::ChangeEnvironmentListPage(int delta) {
  const int nextPage =
      std::clamp(environmentListPage_ + delta, 1, environmentListTotalPages_);
  if (nextPage == environmentListPage_)
    return;
  environmentListPage_ = nextPage;
  RefreshEnvironmentList();
}

void MainFrame::SearchEnvironmentListByEnvId() {
  const std::string envId =
      environmentSearchEnvIdEdit_
          ? TrimUtf8(environmentSearchEnvIdEdit_->GetValueUtf8())
          : std::string{};
  if (envId.empty()) {
    if (environmentListStatus_) {
      environmentListStatus_->SetText("请输入需要定位的环境 ID。");
    }
    return;
  }
  if (!IsSafeEnvId(envId)) {
    if (environmentListStatus_) {
      environmentListStatus_->SetText(
          "环境 ID 仅支持字母、数字、-、_、:、.，且长度不超过 128。");
    }
    AppendDiagnosticLog(
        Format("== 环境定位 ==\n环境 ID 格式无效：{}", StringFromUtf8(envId))
            .Utf8());
    return;
  }

  environmentListSearchEnvId_ = envId;
  environmentListPage_ = 1;
  AppendDiagnosticLog(
      Format("== 环境定位 ==\n正在通过环境 ID 定位：{}", StringFromUtf8(envId))
          .Utf8());
  RefreshEnvironmentList();
}

void MainFrame::ClearEnvironmentListSearch() {
  if (environmentSearchEnvIdEdit_) {
    environmentSearchEnvIdEdit_->SetValue(std::string_view{});
  }
  if (environmentListSearchEnvId_.empty()) {
    if (environmentListStatus_) {
      environmentListStatus_->SetText("环境 ID 定位条件已清空。");
    }
    RequestUiLayoutRefresh();
    return;
  }
  environmentListSearchEnvId_.clear();
  environmentListPage_ = 1;
  AppendDiagnosticLog("== 环境定位 ==\n已清除环境 ID 定位条件，恢复分页列表。");
  RefreshEnvironmentList();
}

MainFrame::EnvironmentListActionState
MainFrame::GetEnvironmentListActionState(
    const std::vector<std::string> &row) const {
  EnvironmentListActionState action;
  const std::string envId =
      row.empty() || row[0] == "-" ? std::string{} : row[0];
  int status = -1;
  int progress = -1;
  std::string statusName;

  if (!envId.empty()) {
    const auto it = environmentRuntimeStates_.find(envId);
    if (it != environmentRuntimeStates_.end()) {
      status = it->second.status;
      progress = it->second.progress;
      statusName = it->second.statusName;
    }
  }

  if (status < 0 && row.size() > kEnvironmentListHiddenStatusColumn) {
    statusName = row[kEnvironmentListHiddenStatusColumn] == "-"
                     ? std::string{}
                     : row[kEnvironmentListHiddenStatusColumn];
    status = ParseBrowserStatusNumber(statusName);
  }

  if (BrowserStatusLooksOpening(status, statusName, progress)) {
    action.kind = EnvironmentListActionKind::Opening;
    action.progress = progress;
    action.text = LocalizedCopy("打开中", "開啟中", "Opening");
    return action;
  }
  if (BrowserStatusLooksClosing(status, statusName)) {
    action.kind = EnvironmentListActionKind::Closing;
    action.progress = progress;
    action.text = LocalizedCopy("关闭中", "關閉中", "Closing");
    return action;
  }
  if (BrowserStatusLooksRunning(status, statusName)) {
    action.kind = EnvironmentListActionKind::Close;
    action.progress = 100;
    action.text = LocalizedCopy("关闭", "關閉", "Close");
    return action;
  }
  action.kind = EnvironmentListActionKind::Open;
  action.progress = -1;
  action.text = LocalizedCopy("打开", "開啟", "Open");
  return action;
}

std::string MainFrame::EnvironmentListActionText(
    const std::vector<std::string> &row) const {
  const auto action = GetEnvironmentListActionState(row);
  if (action.kind == EnvironmentListActionKind::Opening ||
      action.kind == EnvironmentListActionKind::Closing) {
    return EnvironmentActionProgressText(action.text.c_str(), action.progress);
  }
  return action.text;
}

std::string MainFrame::EnvironmentListDisplayColumnValue(
    const std::vector<std::string> &row, std::size_t column) const {
  std::string value;
  if (column < row.size()) {
    value = row[column];
  }

  if (column == kEnvironmentListHiddenStatusColumn &&
      TrimUtf8(value).empty() &&
      !TrimUtf8(row.empty() ? std::string{} : row[0]).empty()) {
    const auto runtime = environmentRuntimeStates_.find(TrimUtf8(row[0]));
    if (runtime != environmentRuntimeStates_.end()) {
      if (!runtime->second.statusName.empty()) {
        value = runtime->second.statusName;
      } else if (runtime->second.status >= 0) {
        value = std::to_string(runtime->second.status);
      }
    }
  }
  return NonEmptyOrDash(value);
}

std::vector<std::size_t>
MainFrame::BuildEnvironmentListVisibleDataColumns() const {
  std::vector<std::size_t> columns;
  columns.reserve(kEnvironmentListDataColumns);
  for (std::size_t column = 0; column < kEnvironmentListDataColumns;
       ++column) {
    if (column == kEnvironmentListColumnSerial) {
      continue;
    }
    columns.push_back(column);
  }
  return columns;
}

void MainFrame::ApplyEnvironmentListHeaderColumns(
    const std::vector<std::size_t> &visibleColumns) {
  if (!environmentList_)
    return;
  auto *header = environmentList_->GetHeader();
  if (!header)
    return;

  const std::size_t visibleHeaderColumns =
      visibleColumns.size() + kEnvironmentListBatchOpenColumns +
      kEnvironmentListActionColumns;

  for (std::size_t i = 0; i < kEnvironmentListVisibleColumns; ++i) {
    if (auto *child = header->GetChild(i)) {
      child->SetVisible(i < visibleHeaderColumns);
    }
  }
}

void MainFrame::RenderEnvironmentListRows() {
  if (!environmentList_)
    return;

  const auto visibleColumns = BuildEnvironmentListVisibleDataColumns();
  ApplyEnvironmentListHeaderColumns(visibleColumns);

  const int selected = environmentList_->GetCurSel();
  environmentList_->ClearItems();
  for (std::size_t rowIndex = 0; rowIndex < environmentListRows_.size();
       ++rowIndex) {
    const auto &row = environmentListRows_[rowIndex];
    const std::string envId =
        row.empty() || row[0] == "-" ? std::string{} : TrimUtf8(row[0]);
    auto item = std::make_shared<wxui::ListContainerElement>();
    for (const auto column : visibleColumns) {
      item->Add(MakeEnvironmentListCellLabel(
          EnvironmentListDisplayColumnValue(row, column)));
    }

    const auto action = GetEnvironmentListActionState(row);
    const bool canToggleBatch =
        kEnvironmentListBatchOpenEnabled && !envId.empty() &&
        action.kind == EnvironmentListActionKind::Open;
    const bool canToggleClean =
        kEnvironmentListCleanBeforeOpenEnabled && !envId.empty() &&
        action.kind == EnvironmentListActionKind::Open;
    auto batchOption = MakeEnvironmentListCheckbox(
        kEnvironmentListBatchOpenEnabled &&
            environmentBatchOpenEnvIds_.count(envId) > 0,
        canToggleBatch);
    const int batchRowIndex = static_cast<int>(rowIndex);
    batchOption->Bind("click", [this, batchRowIndex](const wxui::NotifyEvent &) {
      ToggleEnvironmentListBatchOpenSelection(batchRowIndex);
    });
    item->Add(MakeEnvironmentListCheckboxCell(batchOption));

    auto cleanOption = MakeEnvironmentListCheckbox(
        kEnvironmentListCleanBeforeOpenEnabled &&
            environmentCleanBeforeOpenEnvIds_.count(envId) > 0,
        canToggleClean);
    const int cleanRowIndex = static_cast<int>(rowIndex);
    cleanOption->Bind("click", [this, cleanRowIndex](const wxui::NotifyEvent &) {
      ToggleEnvironmentListCleanUserDataSelection(cleanRowIndex);
    });
    item->Add(MakeEnvironmentListCheckboxCell(cleanOption));

    if (action.kind == EnvironmentListActionKind::Opening ||
        action.kind == EnvironmentListActionKind::Closing) {
      item->Add(MakeEnvironmentListProgressCell(action.text, action.progress));
    } else {
      auto button = MakeEnvironmentListActionButton(
          action.text, action.kind == EnvironmentListActionKind::Close);
      const int buttonRowIndex = static_cast<int>(rowIndex);
      button->Bind("click", [this, buttonRowIndex](const wxui::NotifyEvent &) {
        OnEnvironmentListActionButton(buttonRowIndex);
      });
      item->Add(MakeEnvironmentListButtonCell(button));
    }

    environmentList_->AppendContainerItem(item, kEnvironmentListRowHeight);
  }
  if (selected >= 0 &&
      selected < static_cast<int>(environmentListRows_.size())) {
    environmentList_->SelectItem(selected, false);
  }
}

void MainFrame::ToggleEnvironmentListBatchOpenSelection(int rowIndex) {
  if (!kEnvironmentListBatchOpenEnabled) {
    if (environmentListStatus_) {
      environmentListStatus_->SetText("批量启动功能暂未启用。");
    }
    RequestUiLayoutRefresh();
    return;
  }
  if (rowIndex < 0 ||
      rowIndex >= static_cast<int>(environmentListRows_.size())) {
    return;
  }
  const auto &row = environmentListRows_[static_cast<std::size_t>(rowIndex)];
  const std::string envId =
      row.empty() || row[0] == "-" ? std::string{} : TrimUtf8(row[0]);
  if (envId.empty()) {
    if (environmentListStatus_) {
      environmentListStatus_->SetText("当前环境项没有可用的 envId。");
    }
    return;
  }

  const auto action = GetEnvironmentListActionState(row);
  if (action.kind != EnvironmentListActionKind::Open) {
    if (environmentListStatus_) {
      environmentListStatus_->SetText("当前状态不适合批量启动：" +
                                      EnvironmentListActionText(row));
    }
    return;
  }

  if (!environmentBatchOpenEnvIds_.erase(envId)) {
    environmentBatchOpenEnvIds_.insert(envId);
  }
  const bool selected = environmentBatchOpenEnvIds_.count(envId) > 0;
  if (environmentListStatus_) {
    environmentListStatus_->SetText(
        Format("{}批量启动环境：{}",
               selected ? "已加入" : "已移除", StringFromUtf8(envId))
            .Utf8());
  }
  RenderEnvironmentListRows();
  if (environmentList_) {
    environmentList_->SelectItem(rowIndex, false);
  }
  RequestUiLayoutRefresh();
}

void MainFrame::ToggleEnvironmentListCleanUserDataSelection(int rowIndex) {
  if (!kEnvironmentListCleanBeforeOpenEnabled) {
    if (environmentListStatus_) {
      environmentListStatus_->SetText("启动前清理功能暂未启用。");
    }
    RequestUiLayoutRefresh();
    return;
  }
  if (rowIndex < 0 ||
      rowIndex >= static_cast<int>(environmentListRows_.size())) {
    return;
  }
  const auto &row = environmentListRows_[static_cast<std::size_t>(rowIndex)];
  const std::string envId =
      row.empty() || row[0] == "-" ? std::string{} : TrimUtf8(row[0]);
  if (envId.empty()) {
    if (environmentListStatus_) {
      environmentListStatus_->SetText("当前环境项没有可用的 envId。");
    }
    return;
  }

  const auto action = GetEnvironmentListActionState(row);
  if (action.kind != EnvironmentListActionKind::Open) {
    if (environmentListStatus_) {
      environmentListStatus_->SetText("当前状态不适合启动前清理：" +
                                      EnvironmentListActionText(row));
    }
    return;
  }

  if (!environmentCleanBeforeOpenEnvIds_.erase(envId)) {
    environmentCleanBeforeOpenEnvIds_.insert(envId);
  }
  const bool selected = environmentCleanBeforeOpenEnvIds_.count(envId) > 0;
  if (environmentListStatus_) {
    environmentListStatus_->SetText(
        Format("{}启动前清理 userDataDir：{}",
               selected ? "已启用" : "已关闭", StringFromUtf8(envId))
            .Utf8());
  }
  RenderEnvironmentListRows();
  if (environmentList_) {
    environmentList_->SelectItem(rowIndex, false);
  }
  RequestUiLayoutRefresh();
}

void MainFrame::RunEnvironmentListBatchOpen() {
  if (!kEnvironmentListBatchOpenEnabled) {
    if (environmentListStatus_) {
      environmentListStatus_->SetText("批量启动功能暂未启用。");
    }
    RequestUiLayoutRefresh();
    return;
  }
  if (diagnosticEnvironmentActionRunning_) {
    AppendDiagnosticLog("== 批量启动 ==\n已有环境操作正在执行，请稍候。");
    return;
  }
  if (!BroSDK::Get().IsInitialized()) {
    const std::string message = "SDK 尚未初始化，无法批量启动环境。";
    if (environmentListStatus_) {
      environmentListStatus_->SetText(message);
    }
    AppendDiagnosticLog("== 批量启动 ==\n" + message);
    RequestUiLayoutRefresh();
    return;
  }
  if (environmentListLoading_) {
    const std::string message = "环境列表正在加载，请稍后再批量启动。";
    if (environmentListStatus_) {
      environmentListStatus_->SetText(message);
    }
    AppendDiagnosticLog("== 批量启动 ==\n" + message);
    RequestUiLayoutRefresh();
    return;
  }

  std::vector<std::string> envIds;
  std::vector<std::string> cleanupEnvIds;
  std::unordered_map<std::string, std::string> envDataById;
  int skipped = 0;
  for (std::size_t rowIndex = 0; rowIndex < environmentListRows_.size();
       ++rowIndex) {
    const auto &row = environmentListRows_[rowIndex];
    const std::string envId =
        row.empty() || row[0] == "-" ? std::string{} : TrimUtf8(row[0]);
    if (envId.empty() || environmentBatchOpenEnvIds_.count(envId) == 0) {
      continue;
    }
    const auto action = GetEnvironmentListActionState(row);
    if (action.kind != EnvironmentListActionKind::Open) {
      ++skipped;
      continue;
    }
    envIds.push_back(envId);
    if (rowIndex < environmentListRawJsonRows_.size()) {
      envDataById[envId] = environmentListRawJsonRows_[rowIndex];
    }
    if (environmentCleanBeforeOpenEnvIds_.count(envId) > 0) {
      cleanupEnvIds.push_back(envId);
    }
  }

  if (envIds.empty()) {
    const std::string message =
        skipped > 0
            ? "已选环境当前都不是可启动状态，请等待运行中的操作结束。"
            : "请先在环境列表勾选需要批量启动的环境。";
    if (environmentListStatus_) {
      environmentListStatus_->SetText(message);
    }
    AppendDiagnosticLog("== 批量启动 ==\n" + message);
    RequestUiLayoutRefresh();
    return;
  }

  std::string defaultOpenUrl =
      NormalizeBrowserOpenDefaultUrl(GetEditValueUtf8(uiMgr_, "diagEnvOpenUrl"));
  const std::string openRequest =
      PrettyJsonOrRaw(BuildEnvironmentListBatchOpenRequestJson(
          envIds, envDataById, defaultOpenUrl));
  const std::string cleanupRequest =
      cleanupEnvIds.empty()
          ? std::string{}
          : PrettyJsonOrRaw(BuildBrowserCleanupRequestJson(cleanupEnvIds));
  const std::unordered_set<std::string> cleanupEnvIdSet(cleanupEnvIds.begin(),
                                                        cleanupEnvIds.end());

  SetDiagnosticEnvironmentBusy(true);
  if (environmentListStatus_) {
    environmentListStatus_->SetText(
        Format("正在提交批量启动：{} 个环境，启动前清理 {} 个。",
               envIds.size(), cleanupEnvIds.size())
            .Utf8());
  }
  AppendDiagnosticLog(
      Format("== 批量启动请求 ==\n选中: {} 个\n启动前清理: {} 个\n跳过: {} "
             "个\nBrowserOpen:\n{}{}",
             envIds.size(), cleanupEnvIds.size(), skipped,
             StringFromUtf8(openRequest),
             cleanupRequest.empty()
                 ? String{}
                 : Format("\nBrowserCleanup:\n{}",
                          StringFromUtf8(cleanupRequest)))
          .Utf8(),
      openRequest);
  PersistRuntimeRequest("environment-list", "batch-env-open",
                        "Environment / Batch BrowserOpen", openRequest);
  if (!cleanupRequest.empty()) {
    PersistRuntimeRequest("environment-list", "batch-env-cleanup-before-open",
                          "Environment / Batch BrowserCleanup",
                          cleanupRequest);
  }

  for (const auto &envId : envIds) {
    auto &state = environmentRuntimeStates_[envId];
    const bool cleanupFirst = cleanupEnvIdSet.count(envId) > 0;
    state.status =
        cleanupFirst ? kBrowserStatusPreparing : kBrowserStatusStarting;
    state.progress = 0;
    state.statusName = cleanupFirst ? "Cleaning" : "Starting";
  }
  RenderEnvironmentListRows();
  RequestUiLayoutRefresh();

  auto asyncUiEnabled = asyncUiEnabled_;
  std::thread([this, asyncUiEnabled, envIds, cleanupEnvIds, cleanupRequest,
               openRequest, envDataById = std::move(envDataById),
               defaultOpenUrl] {
    BroSDK::Result cleanupResult;
    std::string effectiveOpenRequest = openRequest;
    std::vector<std::string> openEnvIds = envIds;
    std::vector<std::string> cleanupBlockedEnvIds;
    bool cleanupCalled = true;
    if (!cleanupRequest.empty()) {
      cleanupCalled = BroSDK::Get().BrowserCleanup(cleanupRequest,
                                                   &cleanupResult);
      if (!cleanupCalled && cleanupResult.message.empty()) {
        cleanupResult.ok = false;
        cleanupResult.message = "BroSDK BrowserCleanup 调用失败。";
      }
    } else {
      cleanupResult.ok = true;
      cleanupResult.message = "skip cleanup";
    }

    if (!cleanupRequest.empty()) {
      auto blockedSet = ExtractBrowserCleanupBlockedEnvIds(cleanupResult);
      if (!cleanupResult.ok && blockedSet.empty()) {
        blockedSet.insert(cleanupEnvIds.begin(), cleanupEnvIds.end());
      }
      if (!blockedSet.empty()) {
        openEnvIds.clear();
        openEnvIds.reserve(envIds.size());
        for (const auto &envId : envIds) {
          if (blockedSet.count(envId) == 0) {
            openEnvIds.push_back(envId);
          } else {
            cleanupBlockedEnvIds.push_back(envId);
          }
        }
        effectiveOpenRequest =
            PrettyJsonOrRaw(BuildEnvironmentListBatchOpenRequestJson(
                openEnvIds, envDataById, defaultOpenUrl));
      }
    }

    BroSDK::Result openResult;
    if (!openEnvIds.empty()) {
      const bool openCalled =
          BroSDK::Get().BrowserOpen(effectiveOpenRequest, &openResult);
      if (!openCalled && openResult.message.empty()) {
        openResult.ok = false;
        openResult.message = "BroSDK BrowserOpen 调用失败。";
      }
    } else {
      openResult.ok = false;
      openResult.code = cleanupResult.code;
      openResult.message = cleanupBlockedEnvIds.empty()
                               ? "批量启动请求为空。"
                               : "启动前 BrowserCleanup 失败，本次没有可继续启动的环境。";
    }

    CallAfterIfAlive(asyncUiEnabled,
                     [this, envIds, openEnvIds, cleanupBlockedEnvIds,
                      cleanupRequest, effectiveOpenRequest, cleanupResult,
                      openResult] {
      SetDiagnosticEnvironmentBusy(false);

      if (!cleanupRequest.empty()) {
        AppendDiagnosticLog(
            Format("== 批量启动清理结果 ==\ncode: {}\nok: "
                   "{}\nmessage: {}\nrequest:\n{}\nresponse:\n{}\n",
                   cleanupResult.code, cleanupResult.ok ? "true" : "false",
                   cleanupResult.message, StringFromUtf8(cleanupRequest),
                   StringFromUtf8(cleanupResult.response.empty()
                                      ? "-"
                                      : cleanupResult.response.Utf8()))
                .Utf8(),
            cleanupResult.response.Utf8());
        PersistRuntimeResult("environment-list",
                             "batch-env-cleanup-before-open",
                             "Environment / Batch BrowserCleanup",
                             cleanupRequest, cleanupResult);
      }

      AppendDiagnosticLog(
          Format("== 批量启动提交结果 ==\ncode: {}\nok: "
                 "{}\nmessage: {}\ncleanupBlocked: {}\nrequest:\n{}\nresponse:\n{}\n",
                 openResult.code, openResult.ok ? "true" : "false",
                 openResult.message, cleanupBlockedEnvIds.size(),
                 StringFromUtf8(effectiveOpenRequest),
                 StringFromUtf8(openResult.response.empty()
                                    ? "-"
                                    : openResult.response.Utf8()))
              .Utf8(),
          openResult.response.Utf8());
      PersistRuntimeResult("environment-list", "batch-env-open",
                           "Environment / Batch BrowserOpen",
                           effectiveOpenRequest, openResult);

      for (const auto &envId : cleanupBlockedEnvIds) {
        auto &state = environmentRuntimeStates_[envId];
        state.status = kBrowserStatusStartFailed;
        state.progress = 0;
        state.statusName = "CleanupFailed";
      }

      if (!openResult.ok) {
        for (const auto &envId : openEnvIds) {
          auto &state = environmentRuntimeStates_[envId];
          state.status = kBrowserStatusStartFailed;
          state.progress = 0;
          state.statusName = "StartFailed";
        }
        if (environmentListStatus_) {
          environmentListStatus_->SetText(
              openResult.message.empty()
                  ? "批量启动提交失败。"
                  : openResult.message.Utf8());
        }
      } else if (environmentListStatus_) {
        environmentListStatus_->SetText(
            Format("批量启动请求已提交：{} 个环境，清理阻断 {} 个。",
                   openEnvIds.size(), cleanupBlockedEnvIds.size())
                .Utf8());
      }
      RenderEnvironmentListRows();
      RequestUiLayoutRefresh();
    });
  }).detach();
}

void MainFrame::MarkEnvironmentOperated(const std::string &envId) {
  if (envId.empty())
    return;
  AppDatabase::Get().TouchEnvironmentOperation(envId);
  PromoteEnvironmentRow(envId);
}

void MainFrame::PromoteEnvironmentRow(const std::string &envId) {
  if (envId.empty() || environmentListRows_.size() < 2)
    return;

  const auto rowIt = std::find_if(
      environmentListRows_.begin(), environmentListRows_.end(),
      [&envId](const std::vector<std::string> &row) {
        return !row.empty() && row[0] == envId;
      });
  if (rowIt == environmentListRows_.end() ||
      rowIt == environmentListRows_.begin()) {
    return;
  }

  const std::size_t index =
      static_cast<std::size_t>(std::distance(environmentListRows_.begin(),
                                            rowIt));
  auto row = std::move(*rowIt);
  environmentListRows_.erase(rowIt);
  environmentListRows_.insert(environmentListRows_.begin(), std::move(row));

  if (index < environmentListRawJsonRows_.size()) {
    auto rawJson = std::move(environmentListRawJsonRows_[index]);
    environmentListRawJsonRows_.erase(environmentListRawJsonRows_.begin() +
                                      static_cast<std::ptrdiff_t>(index));
    environmentListRawJsonRows_.insert(environmentListRawJsonRows_.begin(),
                                       std::move(rawJson));
  }

  RenderEnvironmentListRows();
  if (environmentList_) {
    environmentList_->SelectItem(0, false);
  }
}

bool MainFrame::RemoveEnvironmentFromList(const std::string &envId) {
  if (envId.empty())
    return false;

  const auto rowIt = std::find_if(
      environmentListRows_.begin(), environmentListRows_.end(),
      [&envId](const std::vector<std::string> &row) {
        return !row.empty() && TrimUtf8(row[0]) == envId;
      });
  if (rowIt == environmentListRows_.end()) {
    return false;
  }

  const auto index =
      static_cast<std::size_t>(std::distance(environmentListRows_.begin(),
                                            rowIt));
  environmentListRows_.erase(rowIt);
  if (index < environmentListRawJsonRows_.size()) {
    environmentListRawJsonRows_.erase(
        environmentListRawJsonRows_.begin() +
        static_cast<std::ptrdiff_t>(index));
  }

  if (environmentListTotalCount_ > 0) {
    --environmentListTotalCount_;
  }
  environmentListTotalPages_ = std::max(
      1, (environmentListTotalCount_ + environmentListPageSize_ - 1) /
             std::max(1, environmentListPageSize_));
  environmentListPage_ =
      std::clamp(environmentListPage_, 1, environmentListTotalPages_);

  RenderEnvironmentListRows();
  if (environmentListRows_.empty() && !environmentListSearchEnvId_.empty()) {
    if (environmentListStatus_) {
      environmentListStatus_->SetText("当前搜索结果已被销毁。");
    }
  }
  RequestUiLayoutRefresh();
  return true;
}

void MainFrame::ForgetDestroyedEnvironment(const std::string &envId) {
  const std::string normalizedEnvId = TrimUtf8(envId);
  if (normalizedEnvId.empty())
    return;

  std::string dbError;
  if (!AppDatabase::Get().DeleteEnvironment(normalizedEnvId, &dbError) &&
      !dbError.empty()) {
    AppendSharedLog("环境缓存",
                    Format("移除已销毁环境缓存失败 envId={}：{}",
                           StringFromUtf8(normalizedEnvId),
                           StringFromUtf8(dbError))
                        .Utf8(),
                    {}, JsonLogLevel::Warn);
  }
  environmentRuntimeStates_.erase(normalizedEnvId);
  environmentBatchOpenEnvIds_.erase(normalizedEnvId);
  environmentCleanBeforeOpenEnvIds_.erase(normalizedEnvId);
  environmentCacheSynced_ = false;

  const bool removed = RemoveEnvironmentFromList(normalizedEnvId);
  if (environmentListStatus_) {
    environmentListStatus_->SetText(
        removed ? Format("已销毁并移除环境：{}",
                         StringFromUtf8(normalizedEnvId))
                      .Utf8()
                : Format("已销毁环境：{}，本地列表无需移除。",
                         StringFromUtf8(normalizedEnvId))
                      .Utf8());
  }
  RequestUiLayoutRefresh();
}

void MainFrame::OnEnvironmentListItemClicked(int rowIndex,
                                             const std::string &column) {
  int columnIndex = -1;
  try {
    columnIndex = std::stoi(column);
  } catch (...) {
    columnIndex = -1;
  }
  const int batchColumn =
      static_cast<int>(BuildEnvironmentListVisibleDataColumns().size());
  const int cleanColumn = batchColumn + 1;
  const int actionColumn = batchColumn + 2;
  if (rowIndex < 0 ||
      rowIndex >= static_cast<int>(environmentListRows_.size())) {
    return;
  }
  if (columnIndex == batchColumn) {
    if (!kEnvironmentListBatchOpenEnabled) {
      if (environmentListStatus_) {
        environmentListStatus_->SetText("批量启动功能暂未启用。");
      }
      RequestUiLayoutRefresh();
      return;
    }
    ToggleEnvironmentListBatchOpenSelection(rowIndex);
    return;
  }
  if (columnIndex == cleanColumn) {
    if (!kEnvironmentListCleanBeforeOpenEnabled) {
      if (environmentListStatus_) {
        environmentListStatus_->SetText("启动前清理功能暂未启用。");
      }
      RequestUiLayoutRefresh();
      return;
    }
    ToggleEnvironmentListCleanUserDataSelection(rowIndex);
    return;
  }
  if (columnIndex != actionColumn) {
    return;
  }

  const auto action =
      GetEnvironmentListActionState(environmentListRows_[rowIndex]);
  if (action.kind == EnvironmentListActionKind::Opening ||
      action.kind == EnvironmentListActionKind::Closing) {
    if (environmentListStatus_) {
      environmentListStatus_->SetText(EnvironmentListActionText(
          environmentListRows_[rowIndex]));
    }
    RequestUiLayoutRefresh();
    return;
  }
  OnEnvironmentListActionButton(rowIndex);
}

void MainFrame::SetEnvironmentRuntimeState(const std::string &envId,
                                           int status, int progress,
                                           const std::string &statusName) {
  if (envId.empty())
    return;
  auto &state = environmentRuntimeStates_[envId];
  state.status = status;
  state.progress = progress;
  state.statusName = statusName;
  RenderEnvironmentListRows();
  RequestUiLayoutRefresh();
}

void MainFrame::OnEnvironmentListActionButton(int rowIndex) {
  if (rowIndex < 0 ||
      rowIndex >= static_cast<int>(environmentListRows_.size())) {
    return;
  }

  if (environmentList_) {
    environmentList_->SelectItem(rowIndex, false);
  }

  const auto &row = environmentListRows_[static_cast<std::size_t>(rowIndex)];
  const auto field = [&row](std::size_t index) -> std::string {
    if (index >= row.size())
      return {};
    return row[index] == "-" ? std::string{} : row[index];
  };
  const std::string envId = field(0);
  if (!envId.empty()) {
    SetEditValueUtf8(uiMgr_, "diagEnvCommandId", envId);
    UpdateDiagnosticEnvironmentOperationJson();
  }
  if (envId.empty()) {
    if (environmentListStatus_) {
      environmentListStatus_->SetText("当前环境项没有可用的 envId。");
    }
    return;
  }

  const auto action = GetEnvironmentListActionState(row);
  if (action.kind == EnvironmentListActionKind::Opening ||
      action.kind == EnvironmentListActionKind::Closing) {
    if (environmentListStatus_) {
      environmentListStatus_->SetText(EnvironmentListActionText(row));
    }
    return;
  }

  if (action.kind == EnvironmentListActionKind::Close) {
    if (diagnosticEnvironmentActionRunning_) {
      AppendDiagnosticLog("== 环境生命周期 ==\n已有环境操作正在执行，请稍候。");
      return;
    }
    if (!BroSDK::Get().IsInitialized()) {
      if (environmentListStatus_) {
        environmentListStatus_->SetText("SDK 尚未初始化，无法关闭环境。");
      }
      return;
    }
    const std::string request =
        PrettyJsonOrRaw(BuildBrowserCloseRequestJson(envId));
    SetEditValueUtf8(uiMgr_, "diagEnvCloseId", envId);
    SetRichEditValueUtf8(uiMgr_, "diagEnvCloseJson", request);
    SetEnvironmentRuntimeState(envId, kBrowserStatusStopping, 0, "Stopping");
    RunDiagnosticEnvironmentPreparedAction("diag-env-close",
                                           "Environment / BrowserClose",
                                           request, false);
    return;
  }

  OnEnvironmentListItemActivated(rowIndex);
}

void MainFrame::UpdateEnvironmentRuntimeFromSdkEvent(
    const std::string &payload) {
  rapidjson::Document doc;
  if (payload.empty() ||
      doc.Parse(payload.data(), payload.size()).HasParseError() ||
      !doc.IsObject()) {
    return;
  }

  const std::string type =
      FindDisplayField(doc, {"type", "event", "eventName", "name"});
  const std::string lowerType = ToLowerAscii(type);
  if (lowerType.find("browser-open") == std::string::npos &&
      lowerType.find("browser-close") == std::string::npos) {
    return;
  }

  bool changed = false;
  auto applyStatus = [&](const rapidjson::Value &value,
                         bool allowTypeFallback) {
    if (!value.IsObject())
      return;
    const std::string envId = ExtractEnvIdFromValue(value);
    if (envId.empty())
      return;

    auto &state = environmentRuntimeStates_[envId];
    int status = state.status;
    int progress = state.progress;
    std::string statusName = state.statusName;

    if (const auto *statusValue = FindMember(value, {"status"})) {
      status = JsonValueToInt(*statusValue, status);
    }
    if (const auto *progressValue =
            FindMember(value, {"progress", "percent"})) {
      progress = JsonValueToInt(*progressValue, progress);
    }
    const std::string displayName =
        FindDisplayField(value, {"statusName", "stateName", "statusText"});
    if (!displayName.empty()) {
      statusName = displayName;
    }

    if (allowTypeFallback &&
        lowerType.find("browser-open-success") != std::string::npos) {
      status = kBrowserStatusStarted;
      progress = 100;
      statusName = "Started";
    } else if (allowTypeFallback &&
               lowerType.find("browser-close-success") != std::string::npos) {
      status = kBrowserStatusStopped;
      progress = 100;
      statusName = "Stopped";
    } else if (allowTypeFallback &&
               lowerType.find("browser-open-failed") != std::string::npos) {
      status = kBrowserStatusStartFailed;
      if (progress < 0)
        progress = 0;
      statusName = "StartFailed";
    } else if (allowTypeFallback &&
               lowerType.find("browser-close-failed") != std::string::npos) {
      status = kBrowserStatusStopFailed;
      if (progress < 0)
        progress = 0;
      statusName = "StopFailed";
    } else if (allowTypeFallback &&
               lowerType.find("browser-open") != std::string::npos &&
               status < 0) {
      status = kBrowserStatusStarting;
      statusName = "Starting";
    } else if (allowTypeFallback &&
               lowerType.find("browser-close") != std::string::npos &&
               status < 0) {
      status = kBrowserStatusStopping;
      statusName = "Stopping";
    }

    if (state.status != status || state.progress != progress ||
        state.statusName != statusName) {
      state.status = status;
      state.progress = progress;
      state.statusName = std::move(statusName);
      changed = true;
    }
  };

  applyStatus(doc, true);
  if (const auto *data = FindMember(doc, {"data", "payload", "result"})) {
    applyStatus(*data, true);
    if (data->IsObject()) {
      if (const auto *envList = FindMember(*data, {"envList", "envs"})) {
        if (envList->IsArray()) {
          for (const auto &item : envList->GetArray()) {
            applyStatus(item, false);
          }
        }
      }
    }
  }
  if (const auto *envList = FindMember(doc, {"envList", "envs"})) {
    if (envList->IsArray()) {
      for (const auto &item : envList->GetArray()) {
        applyStatus(item, false);
      }
    }
  }

  if (changed) {
    RenderEnvironmentListRows();
    RequestUiLayoutRefresh();
  }
}

void MainFrame::OnEnvironmentListItemActivated(int rowIndex) {
  if (rowIndex < 0 ||
      rowIndex >= static_cast<int>(environmentListRows_.size())) {
    return;
  }
  if (diagnosticEnvironmentActionRunning_) {
    AppendDiagnosticLog("== 环境信息 ==\n已有环境操作正在执行，请稍候。");
    return;
  }

  const auto &row = environmentListRows_[static_cast<std::size_t>(rowIndex)];
  const auto field = [&row](std::size_t index) -> std::string {
    if (index >= row.size())
      return {};
    return row[index] == "-" ? std::string{} : row[index];
  };

  EnvironmentParameterValues values;
  values.envId = field(0);
  values.name = field(1);
  values.status = field(kEnvironmentListHiddenStatusColumn);
  values.updatedAt = field(kEnvironmentListHiddenUpdatedAtColumn);

  if (values.envId.empty()) {
    if (diagnosticStatusLabel_) {
      diagnosticStatusLabel_->SetText(
          std::string("当前环境项没有可用的 envId。"));
    }
    return;
  }
  if (!BroSDK::Get().IsInitialized()) {
    if (diagnosticStatusLabel_) {
      diagnosticStatusLabel_->SetText("SDK 尚未初始化，无法读取环境信息。");
    }
    AppendDiagnosticLog("== 环境信息 ==\nSDK 尚未初始化，无法读取环境信息。");
    RequestUiLayoutRefresh();
    return;
  }

  SetEditValueUtf8(uiMgr_, "diagEnvCommandId", values.envId);
  UpdateDiagnosticEnvironmentOperationJson();
  const std::string request = BuildEnvGetInfoRequestJson(values.envId);
  SetDiagnosticEnvironmentBusy(true);
  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText(
        Format("正在读取环境信息 envId={}...", StringFromUtf8(values.envId))
            .Utf8());
  }
  if (environmentListStatus_) {
    environmentListStatus_->SetText("正在读取环境信息...");
  }
  SetEditValueUtf8(uiMgr_, "diagEnvGetInfoId", values.envId);
  SetRichEditValueUtf8(uiMgr_, "diagEnvGetInfoJson", request);
  AppendDiagnosticLog(Format("== 环境信息请求 ==\nenvId: {}\nrequest:\n{}",
                             StringFromUtf8(values.envId),
                             StringFromUtf8(request))
                          .Utf8(),
                      request);
  PersistRuntimeRequest("environment-list", "diag-env-getinfo",
                        "Environment / GetEnvInfo", request);

  auto asyncUiEnabled = asyncUiEnabled_;
  std::thread([this, asyncUiEnabled, values = std::move(values),
               request]() mutable {
    BroSDK::Result result;
    bool called = BroSDK::Get().GetEnvInfo(request, &result);
    if (!called && result.message.empty()) {
      result.ok = false;
      result.message = "BroSDK GetEnvInfo 调用失败。";
    }

    CallAfterIfAlive(asyncUiEnabled,
                     [this, values = std::move(values), request,
                      result = std::move(result)]() mutable {
      SetDiagnosticEnvironmentBusy(false);

      const std::string response = result.response.Utf8();
      const std::string displayResponse =
          response.empty() ? result.message.Utf8() : response;
      std::string dataJson;
      std::string errorMessage;
      const bool hasData = result.ok && ExtractResponseDataJson(
                                            response, &dataJson, &errorMessage);

      AppendDiagnosticLog(
          Format(
              "== 环境信息结果 ==\ncode: {}\nok: {}\nmessage: "
              "{}\nrequest:\n{}\nresponse:\n{}\n",
              result.code, result.ok ? "true" : "false", result.message,
              StringFromUtf8(request),
              StringFromUtf8(displayResponse.empty() ? "-" : displayResponse))
              .Utf8(),
          response);
      PersistRuntimeResult("environment-list", "diag-env-getinfo",
                           "Environment / GetEnvInfo", request, result);

      if (!hasData) {
        if (errorMessage.empty()) {
          errorMessage = result.message.empty() ? "GetEnvInfo 执行失败。"
                                                : result.message.Utf8();
        }
        if (diagnosticStatusLabel_) {
          diagnosticStatusLabel_->SetText(errorMessage);
        }
        if (environmentListStatus_) {
          environmentListStatus_->SetText(errorMessage);
        }
        RequestUiLayoutRefresh();
        return;
      }

      if (diagnosticStatusLabel_) {
        diagnosticStatusLabel_->SetText("环境信息读取完成，请确认打开参数。");
      }
      if (environmentListStatus_) {
        environmentListStatus_->SetText("环境信息读取完成，请确认打开参数。");
      }

      AppDatabase::EnvironmentRecord record;
      record.envId = values.envId;
      record.name = values.name;
      record.status = values.status;
      record.updatedAt = values.updatedAt;
      record.dataJson = dataJson;
      record.source = "GetEnvInfo";
      AppDatabase::Get().UpsertEnvironment(record);
      AppDatabase::Get().SaveEnvironmentSnapshot(values.envId, "GetEnvInfo",
                                                 dataJson);

      OpenEnvironmentValues openValues = BuildOpenEnvironmentValues(
          values.envId, dataJson,
          NormalizeBrowserOpenDefaultUrl(
              GetEditValueUtf8(uiMgr_, "diagEnvOpenUrl")));
      OpenEnvironmentDialog dialog(this, std::move(openValues));
      if (dialog.ShowModal() == wxID_OK) {
        const auto &open = dialog.values();
        const bool cleanupBeforeOpen =
            environmentCleanBeforeOpenEnvIds_.count(open.envId) > 0;
        SetEditValueUtf8(uiMgr_, "diagEnvOpenId", open.envId);
        SetRichEditValueUtf8(uiMgr_, "diagEnvOpenJson", open.requestJson);
        AppendDiagnosticLog(
            Format("== 打开环境请求 ==\nenvId: {}\nrequest:\n{}",
                   StringFromUtf8(open.envId), StringFromUtf8(open.requestJson))
                .Utf8(),
            open.requestJson);
        SetEnvironmentRuntimeState(
            open.envId,
            cleanupBeforeOpen ? kBrowserStatusPreparing
                              : kBrowserStatusStarting,
            0, cleanupBeforeOpen ? "Cleaning" : "Starting");
        RunDiagnosticEnvironmentPreparedAction("diag-env-open",
                                               "Environment / BrowserOpen",
                                               open.requestJson, false,
                                               open.requestCacheUpdated,
                                               cleanupBeforeOpen);
      }
      RequestUiLayoutRefresh();
    });
  }).detach();
}

void MainFrame::ShowEnvironmentListContextMenu(int rowIndex, int x, int y) {
  if (rowIndex < 0 ||
      rowIndex >= static_cast<int>(environmentListRows_.size())) {
    return;
  }

  const auto &row = environmentListRows_[static_cast<std::size_t>(rowIndex)];
  const std::string envId =
      row.empty() || row[0] == "-" ? std::string{} : TrimUtf8(row[0]);
  const bool envCheckEnabled =
      !envId.empty() && BroSDK::Get().IsInitialized() &&
      GetEnvironmentListActionState(row).kind ==
          EnvironmentListActionKind::Close;

  std::vector<wxui::MenuItemSpec> items;
  auto addItem = [&items](const std::string &name, const std::string &text,
                          bool enabled = true) {
    wxui::MenuItemSpec item;
    item.name = name;
    item.text = text;
    item.enabled = enabled;
    items.push_back(std::move(item));
  };
  addItem("diag-env-open",
          LocalizedCopy("打开环境...", "開啟環境...", "Open Environment..."));
  addItem("diag-env-close",
          LocalizedCopy("关闭环境", "關閉環境", "Close Environment"));
  addItem("diag-env-getinfo",
          LocalizedCopy("环境信息...", "環境資訊...", "Environment Info..."));
  addItem("diag-env-check",
          LocalizedCopy("指纹复查", "指紋複查", "Fingerprint Check"),
          envCheckEnabled);
  addItem(
      "diag-env-cookies",
      LocalizedCopy("查看 cookies...", "查看 cookies...", "View Cookies..."));
  addItem("diag-env-cookies-edit", "[cookies-edit]");
  wxui::MenuItemSpec separator;
  separator.separator = true;
  items.push_back(separator);
  addItem("diag-env-update",
          LocalizedCopy("更新环境...", "更新環境...", "Update Environment..."));
  addItem("diag-env-destroy", LocalizedCopy("销毁环境...", "銷毀環境...",
                                            "Destroy Environment..."));

  wxWindow *owner = environmentList_ ? environmentList_->GetManager() : nullptr;
  const std::string action =
      wxui::ShowPopupMenu(owner ? owner : static_cast<wxWindow *>(this), items,
                          owner ? wxPoint(x, y) : wxDefaultPosition);
  if (!action.empty()) {
    RunEnvironmentListOperation(action, rowIndex);
  }
}

void MainFrame::RequestAndShowEnvironmentInfoDialog(int rowIndex) {
  if (rowIndex < 0 ||
      rowIndex >= static_cast<int>(environmentListRows_.size())) {
    return;
  }
  if (diagnosticEnvironmentActionRunning_) {
    AppendDiagnosticLog("== 环境信息 ==\n已有环境操作正在执行，请稍候。");
    return;
  }

  const auto &row = environmentListRows_[static_cast<std::size_t>(rowIndex)];
  const auto field = [&row](std::size_t index) -> std::string {
    if (index >= row.size())
      return {};
    return row[index] == "-" ? std::string{} : row[index];
  };

  EnvironmentParameterValues values;
  values.envId = field(0);
  values.name = field(1);
  values.status = field(kEnvironmentListHiddenStatusColumn);
  values.updatedAt = field(kEnvironmentListHiddenUpdatedAtColumn);
  values.dialogTitle =
      LocalizedCopy("环境信息", "環境資訊", "Environment Info");
  values.dialogHint =
      LocalizedCopy("已请求 GetEnvInfo，下面直接回显后端返回的环境数据。",
                    "已請求 GetEnvInfo，下方直接回顯後端返回的環境資料。",
                    "GetEnvInfo has been requested; backend environment data "
                    "is shown below.");
  values.statusText =
      LocalizedCopy("正在读取环境信息...", "正在讀取環境資訊...",
                    "Reading environment info...");
  values.applyText = LocalizedCopy("关闭", "關閉", "Close");
  values.jsonLabel =
      LocalizedCopy("返回 JSON", "返回 JSON", "Response JSON");
  values.viewOnly = true;
  values.hideUrl = true;
  values.requestJsonReadOnly = true;

  if (values.envId.empty()) {
    if (environmentListStatus_) {
      environmentListStatus_->SetText("当前环境没有可用的 envId。");
    }
    return;
  }
  if (!BroSDK::Get().IsInitialized()) {
    const std::string message = "SDK 尚未初始化，无法读取环境信息。";
    if (environmentListStatus_) {
      environmentListStatus_->SetText(message);
    }
    if (diagnosticStatusLabel_) {
      diagnosticStatusLabel_->SetText(message);
    }
    AppendDiagnosticLog("== 环境信息 ==\n" + message);
    RequestUiLayoutRefresh();
    return;
  }

  SetEditValueUtf8(uiMgr_, "diagEnvGetInfoId", values.envId);
  const std::string request = BuildEnvGetInfoRequestJson(values.envId);
  SetRichEditValueUtf8(uiMgr_, "diagEnvGetInfoJson", request);
  SetDiagnosticEnvironmentBusy(true);
  if (environmentListStatus_) {
    environmentListStatus_->SetText("正在读取环境信息...");
  }
  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText(
        Format("正在读取环境信息 envId={}...", StringFromUtf8(values.envId))
            .Utf8());
  }
  AppendDiagnosticLog(Format("== 环境信息请求 ==\nenvId: {}\nrequest:\n{}",
                             StringFromUtf8(values.envId),
                             StringFromUtf8(request))
                          .Utf8(),
                      request);
  PersistRuntimeRequest("environment-list", "diag-env-getinfo",
                        "Environment / GetEnvInfo", request);

  auto asyncUiEnabled = asyncUiEnabled_;
  std::thread([this, asyncUiEnabled, values = std::move(values),
               request]() mutable {
    BroSDK::Result result;
    bool called = BroSDK::Get().GetEnvInfo(request, &result);
    if (!called && result.message.empty()) {
      result.ok = false;
      result.message = "BroSDK GetEnvInfo 调用失败。";
    }

    CallAfterIfAlive(asyncUiEnabled,
                     [this, values = std::move(values), request,
                      result = std::move(result)]() mutable {
      SetDiagnosticEnvironmentBusy(false);

      const std::string response = result.response.Utf8();
      const std::string displayResponse =
          response.empty() ? result.message.Utf8() : response;
      std::string dataJson;
      std::string errorMessage;
      const bool hasData = result.ok && ExtractResponseDataJson(
                                            response, &dataJson, &errorMessage);

      AppendDiagnosticLog(
          Format(
              "== 环境信息结果 ==\ncode: {}\nok: {}\nmessage: "
              "{}\nrequest:\n{}\nresponse:\n{}\n",
              result.code, result.ok ? "true" : "false", result.message,
              StringFromUtf8(request),
              StringFromUtf8(displayResponse.empty() ? "-" : displayResponse))
              .Utf8(),
          response);
      PersistRuntimeResult("environment-list", "diag-env-getinfo",
                           "Environment / GetEnvInfo", request, result);

      if (hasData) {
        values.requestJson = dataJson;
        values.statusText =
            LocalizedCopy("环境信息读取完成。", "環境資訊讀取完成。",
                          "Environment info loaded.");
        if (diagnosticStatusLabel_) {
          diagnosticStatusLabel_->SetText("环境信息读取完成。");
        }
        if (environmentListStatus_) {
          environmentListStatus_->SetText("环境信息读取完成。");
        }

        AppDatabase::EnvironmentRecord record;
        record.envId = values.envId;
        record.name = values.name;
        record.status = values.status;
        record.updatedAt = values.updatedAt;
        record.dataJson = dataJson;
        record.source = "GetEnvInfo";
        AppDatabase::Get().UpsertEnvironment(record);
        AppDatabase::Get().SaveEnvironmentSnapshot(values.envId, "GetEnvInfo",
                                                   dataJson);
      } else {
        if (errorMessage.empty()) {
          errorMessage = result.message.empty() ? "GetEnvInfo 执行失败。"
                                                : result.message.Utf8();
        }
        values.requestJson =
            displayResponse.empty() ? errorMessage : displayResponse;
        values.statusText = errorMessage;
        if (diagnosticStatusLabel_) {
          diagnosticStatusLabel_->SetText(errorMessage);
        }
        if (environmentListStatus_) {
          environmentListStatus_->SetText(errorMessage);
        }
      }

      values.requestJson = PrettyJsonOrRaw(values.requestJson);
      EnvironmentParameterDialog dialog(this, std::move(values));
      dialog.ShowModal();
      RequestUiLayoutRefresh();
    });
  }).detach();

  RequestUiLayoutRefresh();
}

void MainFrame::RunEnvironmentListEnvCheck(int rowIndex) {
  if (rowIndex < 0 ||
      rowIndex >= static_cast<int>(environmentListRows_.size())) {
    return;
  }

  const auto &row = environmentListRows_[static_cast<std::size_t>(rowIndex)];
  const std::string envId =
      row.empty() || row[0] == "-" ? std::string{} : TrimUtf8(row[0]);
  if (envId.empty()) {
    if (environmentListStatus_) {
      environmentListStatus_->SetText("当前环境没有可用的 envId。");
    }
    return;
  }
  if (!BroSDK::Get().IsInitialized()) {
    const std::string message = "SDK 尚未初始化，无法打开指纹复查页。";
    if (environmentListStatus_) {
      environmentListStatus_->SetText(message);
    }
    if (diagnosticStatusLabel_) {
      diagnosticStatusLabel_->SetText(message);
    }
    AppendDiagnosticLog("== BrowserEnvCheck ==\n" + message);
    RequestUiLayoutRefresh();
    return;
  }

  const auto state = GetEnvironmentListActionState(row);
  if (state.kind != EnvironmentListActionKind::Close) {
    const std::string message =
        Format("环境 {} 未处于运行状态，无法打开指纹复查页。当前状态：{}",
               StringFromUtf8(envId),
               StringFromUtf8(EnvironmentListActionText(row)))
            .Utf8();
    if (environmentListStatus_) {
      environmentListStatus_->SetText(message);
    }
    if (diagnosticStatusLabel_) {
      diagnosticStatusLabel_->SetText(message);
    }
    AppendDiagnosticLog("== BrowserEnvCheck ==\n" + message);
    RequestUiLayoutRefresh();
    return;
  }

  const std::string request = BuildBrowserEnvCheckRequestJson(envId);
  if (environmentListStatus_) {
    environmentListStatus_->SetText(
        Format("正在为环境 {} 打开指纹复查页...", StringFromUtf8(envId)).Utf8());
  }
  if (diagnosticStatusLabel_) {
    diagnosticStatusLabel_->SetText("BrowserEnvCheck 正在执行...");
  }
  AppendDiagnosticLog(
      Format("== BrowserEnvCheck 请求 ==\nenvId: {}\nrequest:\n{}",
             StringFromUtf8(envId), StringFromUtf8(request))
          .Utf8(),
      request);
  PersistRuntimeRequest("environment-list", "diag-env-check",
                        "Environment / BrowserEnvCheck", request);
  RequestUiLayoutRefresh();

  auto asyncUiEnabled = asyncUiEnabled_;
  std::thread([this, asyncUiEnabled, envId, request] {
    BroSDK::Result result;
    const bool called = BroSDK::Get().BrowserEnvCheck(request, &result);
    if (!called && result.message.empty()) {
      result.ok = false;
      result.message = "BroSDK BrowserEnvCheck 调用失败。";
    }

    CallAfterIfAlive(asyncUiEnabled,
                     [this, envId, request, result = std::move(result)] {
      const std::string response = result.response.Utf8();
      const std::string displayResponse =
          response.empty() ? result.message.Utf8() : PrettyJsonOrRaw(response);
      AppendDiagnosticLog(
          Format("== BrowserEnvCheck 结果 ==\ncode: {}\nok: {}\nmessage: {}\n"
                 "request:\n{}\nresponse:\n{}\n",
                 result.code, result.ok ? "true" : "false", result.message,
                 StringFromUtf8(request),
                 StringFromUtf8(displayResponse.empty() ? "-" : displayResponse))
              .Utf8(),
          response);
      PersistRuntimeResult("environment-list", "diag-env-check",
                           "Environment / BrowserEnvCheck", request, result);

      const std::string statusText =
          result.ok ? Format("已在环境 {} 打开指纹复查页。",
                             StringFromUtf8(envId))
                          .Utf8()
                    : Format("指纹复查页打开失败：{}",
                             result.message.empty()
                                 ? StringFromUtf8("BrowserEnvCheck failed")
                                 : result.message)
                          .Utf8();
      if (environmentListStatus_) {
        environmentListStatus_->SetText(statusText);
      }
      if (diagnosticStatusLabel_) {
        diagnosticStatusLabel_->SetText(statusText);
      }
      RequestUiLayoutRefresh();
    });
  }).detach();
}

void MainFrame::RunEnvironmentListOperation(const std::string &action,
                                            int rowIndex) {
  if (rowIndex < 0 ||
      rowIndex >= static_cast<int>(environmentListRows_.size())) {
    return;
  }
  if (action == "diag-env-open") {
    OnEnvironmentListItemActivated(rowIndex);
    return;
  }

  const auto &row = environmentListRows_[static_cast<std::size_t>(rowIndex)];
  const auto field = [&row](std::size_t index) -> std::string {
    if (index >= row.size())
      return {};
    return row[index] == "-" ? std::string{} : row[index];
  };

  EnvironmentParameterValues values;
  values.envId = field(0);
  values.name = field(1);
  values.status = field(kEnvironmentListHiddenStatusColumn);
  values.updatedAt = field(kEnvironmentListHiddenUpdatedAtColumn);
  const std::string rawJson =
      rowIndex < static_cast<int>(environmentListRawJsonRows_.size())
          ? environmentListRawJsonRows_[static_cast<std::size_t>(rowIndex)]
          : std::string{};
  values.applyText = LocalizedCopy("执行", "執行", "Run");

  std::string title;
  bool refreshEnvironmentList = false;
  if (action == "diag-env-cookies") {
    ShowEnvironmentCookiesDialog(values.envId, values.name);
    return;
  }
  if (action == "diag-env-cookies-edit") {
    ShowEnvironmentCookieEditorDialog(values.envId, values.name);
    return;
  }
  if (action == "diag-env-getinfo") {
    RequestAndShowEnvironmentInfoDialog(rowIndex);
    return;
  }
  if (action == "diag-env-check") {
    RunEnvironmentListEnvCheck(rowIndex);
    return;
  }

  if (action == "diag-env-close") {
    title = "Environment / BrowserClose";
    values.dialogTitle = LocalizedCopy("关闭环境参数", "關閉環境參數",
                                       "Close Environment Parameters");
    values.dialogHint = LocalizedCopy(
        "确认参数后将调用 BrowserClose。", "確認參數後將呼叫 BrowserClose。",
        "BrowserClose will be called after confirmation.");
    values.statusText =
        LocalizedCopy("关闭环境以 envId 为准，请确认目标环境。",
                      "關閉環境以 envId 為準，請確認目標環境。",
                      "Close uses envId; confirm the target environment.");
    values.requestJson = BuildBrowserCloseRequestJson(values.envId);
    refreshEnvironmentList = false;
  } else if (action == "diag-env-update") {
    title = "Environment / UpdateEnv";
    values.dialogTitle = LocalizedCopy("更新环境参数", "更新環境參數",
                                       "Update Environment Parameters");
    values.dialogHint =
        LocalizedCopy("确认参数后将调用 EnvUpdate。请求 JSON 是最终发送内容。",
                      "確認參數後將呼叫 EnvUpdate。請求 JSON 是最終送出內容。",
                      "EnvUpdate will be called after confirmation. Request "
                      "JSON is the final payload.");
    values.statusText =
        LocalizedCopy("请在请求 JSON 中确认更新字段后执行。",
                      "請在請求 JSON 中確認更新欄位後執行。",
                      "Confirm update fields in request JSON before running.");
    values.updateRequestControls = true;
    values.requestJsonReadOnly = true;
    values.updateKernel = field(kEnvironmentListColumnKernel);
    values.updateKernelVersion = field(kEnvironmentListColumnKernelVersion);
    values.updateCustomerId = field(kEnvironmentListColumnCustomerId);
    values.updateSerial = field(kEnvironmentListColumnSerial);
    values.hasUpdateRemark =
        LoadEnvironmentRemark(values.envId, &values.updateRemark);
    values.requestJson =
        BuildEnvUpdateRequestJsonFromEnvironment(values.envId, rawJson);
    if (values.requestJson.empty()) {
      values.requestJson = LoadEnvironmentUpdateRequestJson(values.envId);
    }
    if (values.requestJson.empty()) {
      values.requestJson = BuildEnvUpdateRequestJson(values.envId);
    }
    refreshEnvironmentList = true;
  } else if (action == "diag-env-destroy") {
    title = "Environment / DestroyEnv";
    values.dialogTitle = LocalizedCopy("销毁环境参数", "銷毀環境參數",
                                       "Destroy Environment Parameters");
    values.dialogHint = LocalizedCopy(
        "确认参数后将调用 EnvDestroy。", "確認參數後將呼叫 EnvDestroy。",
        "EnvDestroy will be called after confirmation.");
    values.statusText =
        LocalizedCopy("销毁环境不可逆，请确认目标 envId。",
                      "銷毀環境不可逆，請確認目標 envId。",
                      "Destroy is irreversible; confirm the target envId.");
    values.requestJson = BuildDestroyEnvRequestJson(values.envId);
    refreshEnvironmentList = true;
  } else {
    return;
  }

  if (values.envId.empty()) {
    if (diagnosticStatusLabel_) {
      diagnosticStatusLabel_->SetText(
          std::string("当前环境项没有可用的 envId。"));
    }
    return;
  }

  EnvironmentParameterDialog dialog(this, std::move(values));
  if (dialog.ShowModal() != wxID_OK) {
    return;
  }

  const auto &edited = dialog.values();
  std::string request = edited.requestJson;
  std::string errorMessage;
  if (!PatchEnvironmentPayloadEnvId(action, edited.envId, &request,
                                    &errorMessage) ||
      !ValidateJsonPayload(request, &errorMessage)) {
    if (diagnosticStatusLabel_) {
      diagnosticStatusLabel_->SetText(errorMessage);
    }
    AppendDiagnosticLog(
        Format("== 环境右键操作参数失败 ==\n{}\n", StringFromUtf8(errorMessage))
            .Utf8());
    RequestUiLayoutRefresh();
    return;
  }

  request = PrettyJsonOrRaw(request);
  RunDiagnosticEnvironmentPreparedAction(action, title, request,
                                         refreshEnvironmentList);
}

void MainFrame::ShowEnvironmentCookiesDialog(const std::string &envId,
                                             const std::string &name) {
  if (envId.empty()) {
    if (environmentListStatus_) {
      environmentListStatus_->SetText("当前环境没有可用的 envId。");
    }
    return;
  }

  std::string dbError;
  const auto cookies =
      AppDatabase::Get().GetEnvironmentCookies(envId, &dbError);
  EnvironmentCookiesValues values;
  values.envId = envId;
  values.name = name;
  values.cookiesJson = cookies.value_or(std::string{});
  if (values.cookiesJson.empty()) {
    values.cookiesJson = "[]";
    values.statusText =
        LocalizedCopy("暂无 cookies 回调数据。关闭环境后会写入这里。",
                      "暫無 cookies 回調資料。關閉環境後會寫入這裡。",
                      "No cookies callback data yet. It will be saved after "
                      "the environment closes.");
  } else {
    values.cookiesJson = PrettyJsonOrRaw(values.cookiesJson);
    values.statusText = LocalizedCopy(
        "cookies 来自最近一次环境关闭回调。",
        "cookies 來自最近一次環境關閉回調。",
        "Cookies are from the latest environment-close callback.");
  }

  if (!dbError.empty()) {
    values.statusText =
        Format("读取 cookies 失败：{}", StringFromUtf8(dbError)).Utf8();
    values.cookiesJson = "[]";
  }

  EnvironmentCookiesDialog dialog(this, std::move(values));
  dialog.ShowModal();
}

void MainFrame::ShowEnvironmentCookieEditorDialog(const std::string &envId,
                                                  const std::string &name) {
  if (envId.empty()) {
    if (environmentListStatus_)
      environmentListStatus_->SetText("当前环境没有可用的 envId。");
    return;
  }
  if (!BroSDK::Get().IsInitialized()) {
    if (environmentListStatus_)
      environmentListStatus_->SetText(
          "SDK 尚未初始化，无法打开 Cookie 编辑器。");
    return;
  }

  EnvironmentCookieEditorDialog dialog(this, envId, name);
  dialog.StartHistoryLoad();
  dialog.ShowModal();
}

void MainFrame::OnAbout() {
  AboutDialog dlg(this);
  dlg.ShowModal();
}

void MainFrame::OnThirdParty() {
  ThirdPartyDialog dlg(this);
  dlg.ShowModal();
}

} // namespace brostu
