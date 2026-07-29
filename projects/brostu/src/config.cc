#include "brostu.h"
#include "storage.h"

#include <dispatch/path.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <system_error>
#include <utility>
#include <vector>

namespace brostu {
namespace {

#if !defined(BROSTU_BROSDK_RUNTIME_NAME)
#if defined(_WIN32) || defined(_WIN64)
#define BROSTU_BROSDK_RUNTIME_NAME "brosdk.dll"
#elif defined(__APPLE__)
#define BROSTU_BROSDK_RUNTIME_NAME "brosdk.dylib"
#else
#define BROSTU_BROSDK_RUNTIME_NAME "brosdk.so"
#endif
#endif

#if !defined(BROSTU_BROSDK_OUTPUT_SUBDIR)
#define BROSTU_BROSDK_OUTPUT_SUBDIR ""
#endif

constexpr const char *kConfigFileName = "brostu.xml";
constexpr const char *kDatabaseFileName = "brostu.db";
constexpr const char *kRootNodeName = "brostu";
constexpr const char *kSdkLibraryPathNode = "sdkLibraryPath";
constexpr const char *kSdkApiUrlNode = "sdkApiUrl";
constexpr const char *kWorkDirNode = "workDir";
constexpr const char *kExtsDirNode = "extsDir";
constexpr const char *kLogoPathNode = "logoPath";
constexpr const char *kAutoUpdateKernelNode = "autoUpdateKernel";
constexpr const char *kPortNode = "port";
constexpr const char *kDebugNode = "debug";
constexpr const char *kVerboseNode = "verbose";
constexpr const char *kApiKeyNode = "apiKey";
constexpr const char *kUserSigNode = "userSig";
constexpr const char *kUiParamsNode = "uiParams";
constexpr const char *kUiParamNode = "param";
constexpr const char *kUiParamNameAttr = "name";
constexpr const char *kUiSettingPrefix = "ui.";
constexpr const char *kSdkLibraryPathKey = "sdk.sdkLibraryPath";
constexpr const char *kSdkApiUrlKey = "sdk.sdkApiUrl";
constexpr const char *kWorkDirKey = "sdk.workDir";
constexpr const char *kExtsDirKey = "sdk.extsDir";
constexpr const char *kLogoPathKey = "sdk.logoPath";
constexpr const char *kAutoUpdateKernelKey = "sdk.autoUpdateKernel";
constexpr const char *kPortKey = "sdk.port";
constexpr const char *kDebugKey = "sdk.debug";
constexpr const char *kVerboseKey = "sdk.verbose";
constexpr const char *kApiKeyKey = "sdk.apiKey";
constexpr const char *kUserSigKey = "sdk.userSig";

String SdkLibraryFileName() {
  return BROSTU_BROSDK_RUNTIME_NAME;
}

String LegacySdkLibraryFileName() {
#if defined(_WIN32) || defined(_WIN64)
  return "brosdk.dll";
#elif defined(__APPLE__)
  return "brosdk.dylib";
#else
  return "brosdk.so";
#endif
}

std::string PathFilenameUtf8(const dispatch::path::Path &path) {
  return dispatch::path::ToUtf8(path.filename());
}

bool IsSameFilename(std::string lhs, std::string rhs) {
#if defined(_WIN32) || defined(_WIN64)
  std::transform(lhs.begin(), lhs.end(), lhs.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  std::transform(rhs.begin(), rhs.end(), rhs.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
#endif
  return lhs == rhs;
}

bool IsLegacySdkLibraryPath(const dispatch::path::Path &path) {
  const std::string filename = PathFilenameUtf8(path);
  return IsSameFilename(filename, LegacySdkLibraryFileName().Utf8());
}

bool IsSelectableSdkLibraryFileName(const std::string &filename) {
  return IsSameFilename(filename, SdkLibraryFileName().Utf8());
}

bool IsSelectableSdkLibraryPath(const dispatch::path::Path &path) {
  return IsSelectableSdkLibraryFileName(PathFilenameUtf8(path));
}

bool PathExists(const dispatch::path::Path &path) {
  if (path.empty()) {
    return false;
  }
  return dispatch::path::Exists(path);
}

bool PathLooksInsideAppBundleMacOS(const dispatch::path::Path &path) {
  const std::string text = dispatch::path::ToUtf8Generic(path);
  return text.find(".app/Contents/MacOS") != std::string::npos ||
         text.find(".app/Contents/Frameworks") != std::string::npos;
}

dispatch::path::Path
RuntimeRootFromExecutableDir(const dispatch::path::Path &executableDir) {
#if defined(__APPLE__)
  const dispatch::path::Path contentsDir = executableDir.parent_path();
  const dispatch::path::Path bundleDir = contentsDir.parent_path();
  if (executableDir.filename() == "MacOS" &&
      contentsDir.filename() == "Contents" && bundleDir.extension() == ".app") {
    return bundleDir.parent_path();
  }
#endif
  return executableDir;
}

dispatch::path::Path
SdkLibraryPathFromExecutableDir(const dispatch::path::Path &executableDir) {
#if defined(__APPLE__) && defined(BROSTU_DEBUG_BUILD)
  const dispatch::path::Path contentsDir = executableDir.parent_path();
  const dispatch::path::Path bundleDir = contentsDir.parent_path();
  if (executableDir.filename() == "MacOS" &&
      contentsDir.filename() == "Contents" && bundleDir.extension() == ".app") {
    const dispatch::path::Path runtimeRoot = bundleDir.parent_path();
    const char *outputSubdir = BROSTU_BROSDK_OUTPUT_SUBDIR;
    if (outputSubdir && *outputSubdir) {
      return runtimeRoot / outputSubdir / SdkLibraryFileName().Utf8();
    }
    return runtimeRoot / SdkLibraryFileName().Utf8();
  }
#endif
#if defined(__APPLE__) && !defined(BROSTU_DEBUG_BUILD)
  const dispatch::path::Path contentsDir = executableDir.parent_path();
  if (executableDir.filename() == "MacOS" &&
      contentsDir.filename() == "Contents") {
    return contentsDir / "Frameworks" / SdkLibraryFileName().Utf8();
  }
#endif
  return executableDir / SdkLibraryFileName().Utf8();
}

String BoolToString(bool value) {
  return value ? "true" : "false";
}

bool StringToBool(String value, bool fallback) {
  std::string text = value.Utf8();
  const auto begin = text.find_first_not_of(" \t\r\n");
  if (begin == std::string::npos) {
    return fallback;
  }
  const auto end = text.find_last_not_of(" \t\r\n");
  text = text.substr(begin, end - begin + 1);
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  if (text == "true" || text == "1" || text == "yes") {
    return true;
  }
  if (text == "false" || text == "0" || text == "no") {
    return false;
  }
  return fallback;
}

const wxXmlNode *FindChild(const wxXmlNode *root, const String &name) {
  if (!root) {
    return nullptr;
  }

  const auto needle = name.Wx();
  for (auto *node = root->GetChildren(); node; node = node->GetNext()) {
    if (node->GetName() == needle) {
      return node;
    }
  }

  return nullptr;
}

String ReadText(const wxXmlNode *root, const String &name,
                const String &fallback, bool *usedFallback) {
  const wxXmlNode *node = FindChild(root, name);
  if (!node) {
    if (usedFallback) {
      *usedFallback = true;
    }
    return fallback;
  }

  return StringFromWx(node->GetNodeContent());
}

String ReadUserSig(const wxXmlNode *root, const String &fallback,
                   bool *usedFallback) {
  const wxXmlNode *node = FindChild(root, kUserSigNode);
  if (!node) {
    if (usedFallback) {
      *usedFallback = true;
    }
    return fallback;
  }

  return StringFromWx(node->GetNodeContent());
}

String ReadApiKey(const wxXmlNode *root, const String &fallback,
                  bool *usedFallback) {
  const wxXmlNode *node = FindChild(root, kApiKeyNode);
  if (!node) {
    if (usedFallback) {
      *usedFallback = true;
    }
    return fallback;
  }

  return StringFromWx(node->GetNodeContent());
}

std::unordered_map<std::string, String> ReadUiParams(const wxXmlNode *root) {
  std::unordered_map<std::string, String> params;
  const wxXmlNode *paramsNode = FindChild(root, kUiParamsNode);
  if (!paramsNode) {
    return params;
  }

  for (auto *node = paramsNode->GetChildren(); node; node = node->GetNext()) {
    if (node->GetName() != FromUtf8String(kUiParamNode)) {
      continue;
    }
    const std::string name =
        StringFromWx(node->GetAttribute(FromUtf8String(kUiParamNameAttr)))
            .Utf8();
    if (name.empty()) {
      continue;
    }
    params[name] = StringFromWx(node->GetNodeContent());
  }
  return params;
}

uint16_t ReadPort(const wxXmlNode *root, uint16_t fallback,
                  bool *usedFallback) {
  long value = fallback;
  const String text =
      ReadText(root, kPortNode, Format("{}", fallback), usedFallback);
  if (!text.Wx().ToLong(&value) || value < 0 || value > 65535) {
    if (usedFallback) {
      *usedFallback = true;
    }
    return fallback;
  }
  return static_cast<uint16_t>(value);
}

int ReadIntInRange(const wxXmlNode *root, const String &name, int fallback,
                   int minValue, int maxValue, bool *usedFallback) {
  long value = fallback;
  const String text =
      ReadText(root, name, Format("{}", fallback), usedFallback);
  if (!text.Wx().ToLong(&value) || value < minValue || value > maxValue) {
    if (usedFallback) {
      *usedFallback = true;
    }
    return fallback;
  }
  return static_cast<int>(value);
}

uint16_t StringToPortValue(const String &text, uint16_t fallback,
                           bool *usedFallback) {
  long value = fallback;
  if (!text.Wx().ToLong(&value) || value < 0 || value > 65535) {
    if (usedFallback) {
      *usedFallback = true;
    }
    return fallback;
  }
  return static_cast<uint16_t>(value);
}

int StringToIntInRange(const String &text, int fallback, int minValue,
                       int maxValue, bool *usedFallback) {
  long value = fallback;
  if (!text.Wx().ToLong(&value) || value < minValue || value > maxValue) {
    if (usedFallback) {
      *usedFallback = true;
    }
    return fallback;
  }
  return static_cast<int>(value);
}

} // namespace

Config::Config() {
  InitDefaults();
}

Config &Config::Get() {
  static Config instance;
  return instance;
}

bool Config::LoadOrCreate(String *errorMessage) {
  std::lock_guard<std::mutex> lock(mtx_);

  if (!dispatch::path::CreateDirectories(config_dir_)) {
    if (errorMessage) {
      *errorMessage = Format("Failed to create config directory {}.",
                             PathToString(config_dir_));
    }
    return false;
  }

  std::string dbError;
  if (!AppDatabase::Get().Open(brostu_db_path_, &dbError)) {
    if (errorMessage) {
      *errorMessage =
          Format("Failed to open {}: {}.", PathToString(brostu_db_path_),
                 StringFromUtf8(dbError));
    }
    return false;
  }

  if (AppDatabase::Get().GetSetting(kSdkApiUrlKey).has_value()) {
    return LoadFromDatabase(errorMessage);
  }

  if (dispatch::path::IsRegularFile(brostu_xml_path_)) {
    return MigrateXmlToDatabase(errorMessage);
  }

  return SaveToDatabase(errorMessage);
}

bool Config::Save(String *errorMessage) {
  std::lock_guard<std::mutex> lock(mtx_);
  return SaveToDatabase(errorMessage);
}

bool Config::Save(const BroSDK::SDKInit &sdkInit, String *errorMessage) {
  std::lock_guard<std::mutex> lock(mtx_);
  sdk_init_ = sdkInit;
  sdk_init_.sdkLibraryPath = ResolveSdkLibraryPath(sdk_init_.sdkLibraryPath);
  sdk_init_.workDir = ResolveWorkDir(sdk_init_.workDir);
  sdk_init_.extsDir = ResolveExtsDir(sdk_init_.extsDir, sdk_init_.workDir);
  sdk_init_.logoPath = ResolveLogoPath(sdk_init_.logoPath);
  return SaveToDatabase(errorMessage);
}

bool Config::SaveUiParams(const std::unordered_map<std::string, String> &params,
                          String *errorMessage) {
  std::lock_guard<std::mutex> lock(mtx_);
  for (const auto &[name, value] : params) {
    if (name.empty()) {
      continue;
    }
    ui_params_[name] = value;
  }
  return SaveToDatabase(errorMessage);
}

bool Config::OpenRuntimeDatabase(const BroSDK::InitResponse &initResponse,
                                 String *errorMessage) {
  std::lock_guard<std::mutex> lock(mtx_);
  const dispatch::path::Path dbPath = ResolveRuntimeDatabasePath(initResponse);

  std::string dbError;
  if (!AppDatabase::Get().Open(dbPath, &dbError)) {
    if (errorMessage) {
      *errorMessage = Format("Failed to open runtime database {}: {}.",
                             PathToString(dbPath), StringFromUtf8(dbError));
    }
    return false;
  }

  runtime_db_path_ = dbPath;
  if (!LoadUiParamsFromDatabase(dbPath, errorMessage)) {
    return false;
  }
  return SaveToDatabase(errorMessage);
}

BroSDK::SDKInit Config::GetSDKInit() const {
  std::lock_guard<std::mutex> lock(mtx_);
  return sdk_init_;
}

void Config::SetSDKInit(const BroSDK::SDKInit &sdkInit) {
  std::lock_guard<std::mutex> lock(mtx_);
  sdk_init_ = sdkInit;
  sdk_init_.sdkLibraryPath = ResolveSdkLibraryPath(sdk_init_.sdkLibraryPath);
  sdk_init_.workDir = ResolveWorkDir(sdk_init_.workDir);
  sdk_init_.extsDir = ResolveExtsDir(sdk_init_.extsDir, sdk_init_.workDir);
  sdk_init_.logoPath = ResolveLogoPath(sdk_init_.logoPath);
}

std::unordered_map<std::string, String> Config::GetUiParams() const {
  std::lock_guard<std::mutex> lock(mtx_);
  return ui_params_;
}

dispatch::path::Path Config::GetRootDir() const {
  std::lock_guard<std::mutex> lock(mtx_);
  return root_dir_;
}

dispatch::path::Path Config::GetBrosdkPath() const {
  std::lock_guard<std::mutex> lock(mtx_);
  return brosdk_path_;
}

dispatch::path::Path Config::GetConfigPath() const {
  std::lock_guard<std::mutex> lock(mtx_);
  return ActiveDatabasePath();
}

String Config::PathToString(const dispatch::path::Path &path) {
  return StringFromUtf8(dispatch::path::ToUtf8(path));
}

dispatch::path::Path Config::StringToPath(const String &text) {
  return dispatch::path::FromUtf8(text.Utf8());
}

void Config::InitDefaults() {
  root_dir_ =
      StringToPath(StringFromWx(wxStandardPaths::Get().GetExecutablePath()))
          .parent_path();
  brosdk_path_ = SdkLibraryPathFromExecutableDir(root_dir_).lexically_normal();

  const dispatch::path::Path runtimeRoot =
      RuntimeRootFromExecutableDir(root_dir_);
  default_work_dir_ = (runtimeRoot / "bro").lexically_normal();
  default_exts_dir_ = (default_work_dir_ / "exts").lexically_normal();
  config_dir_ = (default_work_dir_ / "data").lexically_normal();
  brostu_xml_path_ = config_dir_ / kConfigFileName;
  brostu_db_path_ = config_dir_ / kDatabaseFileName;
  runtime_db_path_.clear();

  sdk_init_ = BroSDK::SDKInit{};
  sdk_init_.sdkLibraryPath = brosdk_path_;
  sdk_init_.sdkApiUrl = "https://api.brosdk.com";
  sdk_init_.workDir = default_work_dir_;
  sdk_init_.extsDir = default_exts_dir_;
  sdk_init_.logoPath.clear();
  sdk_init_.apiKey.clear();
  sdk_init_.userSig.clear();
  sdk_init_.autoUpdateKernel = -1;
  sdk_init_.port = 65535;
  sdk_init_.debug = false;
  sdk_init_.verbose = false;
}

BroSDK::SDKInit Config::ReadFromXml(const wxXmlNode *root,
                                    bool *usedFallback) const {
  BroSDK::SDKInit result = sdk_init_;
  result.sdkLibraryPath = StringToPath(
      ReadText(root, kSdkLibraryPathNode,
               PathToString(sdk_init_.sdkLibraryPath), usedFallback));
  result.sdkApiUrl =
      ReadText(root, kSdkApiUrlNode, sdk_init_.sdkApiUrl, usedFallback);
  result.workDir = StringToPath(ReadText(
      root, kWorkDirNode, PathToString(sdk_init_.workDir), usedFallback));
  result.extsDir =
      StringToPath(ReadText(root, kExtsDirNode, String{}, usedFallback));
  result.logoPath = StringToPath(ReadText(
      root, kLogoPathNode, PathToString(sdk_init_.logoPath), usedFallback));
  result.autoUpdateKernel =
      ReadIntInRange(root, kAutoUpdateKernelNode, sdk_init_.autoUpdateKernel,
                     -1, 1, usedFallback);
  result.port = ReadPort(root, sdk_init_.port, usedFallback);
  result.debug = StringToBool(
      ReadText(root, kDebugNode, BoolToString(sdk_init_.debug), usedFallback),
      sdk_init_.debug);
  result.verbose =
      StringToBool(ReadText(root, kVerboseNode, BoolToString(sdk_init_.verbose),
                            usedFallback),
                   sdk_init_.verbose);
  result.apiKey = ReadApiKey(root, sdk_init_.apiKey, usedFallback);
  result.userSig = ReadUserSig(root, sdk_init_.userSig, nullptr);
  return result;
}

bool Config::LoadFromDatabase(String *errorMessage) {
  auto &db = AppDatabase::Get();
  const dispatch::path::Path dbPath = ActiveDatabasePath();
  bool usedFallback = false;
  bool readOk = true;
  auto readSetting = [&](const char *key, const String &fallback) -> String {
    std::string dbError;
    const auto value = db.GetSetting(key, &dbError);
    if (!dbError.empty()) {
      readOk = false;
      if (errorMessage) {
        *errorMessage =
            Format("Failed to read {} from {}: {}.", StringFromUtf8(key),
                   PathToString(dbPath), StringFromUtf8(dbError));
      }
      return fallback;
    }
    if (!value.has_value()) {
      usedFallback = true;
      return fallback;
    }
    return StringFromUtf8(*value);
  };

  BroSDK::SDKInit loaded = sdk_init_;
  loaded.sdkLibraryPath = StringToPath(
      readSetting(kSdkLibraryPathKey, PathToString(sdk_init_.sdkLibraryPath)));
  loaded.sdkApiUrl = readSetting(kSdkApiUrlKey, sdk_init_.sdkApiUrl);
  loaded.workDir =
      StringToPath(readSetting(kWorkDirKey, PathToString(sdk_init_.workDir)));
  loaded.extsDir = StringToPath(readSetting(kExtsDirKey, String{}));
  loaded.logoPath =
      StringToPath(readSetting(kLogoPathKey, PathToString(sdk_init_.logoPath)));
  loaded.autoUpdateKernel =
      StringToIntInRange(readSetting(kAutoUpdateKernelKey,
                                     Format("{}", sdk_init_.autoUpdateKernel)),
                         sdk_init_.autoUpdateKernel, -1, 1, &usedFallback);
  loaded.port =
      StringToPortValue(readSetting(kPortKey, Format("{}", sdk_init_.port)),
                        sdk_init_.port, &usedFallback);
  loaded.debug = StringToBool(
      readSetting(kDebugKey, BoolToString(sdk_init_.debug)), sdk_init_.debug);
  loaded.verbose =
      StringToBool(readSetting(kVerboseKey, BoolToString(sdk_init_.verbose)),
                   sdk_init_.verbose);
  loaded.apiKey = readSetting(kApiKeyKey, sdk_init_.apiKey);
  loaded.userSig = readSetting(kUserSigKey, sdk_init_.userSig);
  if (!readOk) {
    return false;
  }

  ui_params_.clear();
  if (!LoadUiParamsFromDatabase(dbPath, errorMessage)) {
    return false;
  }

  const dispatch::path::Path loadedSdkLibraryPath = loaded.sdkLibraryPath;
  const dispatch::path::Path loadedWorkDir = loaded.workDir;
  const dispatch::path::Path loadedExtsDir = loaded.extsDir;
  const dispatch::path::Path loadedLogoPath = loaded.logoPath;
  loaded.sdkLibraryPath = ResolveSdkLibraryPath(loadedSdkLibraryPath);
  loaded.workDir = ResolveWorkDir(loadedWorkDir);
  loaded.extsDir = ResolveExtsDir(loadedExtsDir, loaded.workDir);
  loaded.logoPath = ResolveLogoPath(loadedLogoPath);
  sdk_init_ = loaded;

  if (usedFallback || sdk_init_.sdkLibraryPath != loadedSdkLibraryPath ||
      sdk_init_.workDir != loadedWorkDir ||
      sdk_init_.extsDir != loadedExtsDir ||
      sdk_init_.logoPath != loadedLogoPath) {
    return SaveToDatabase(errorMessage);
  }

  return true;
}

bool Config::LoadUiParamsFromDatabase(const dispatch::path::Path &dbPath,
                                      String *errorMessage) {
  std::string dbError;
  const auto uiSettings =
      AppDatabase::Get().GetSettingsByPrefix(kUiSettingPrefix, &dbError);
  if (!dbError.empty()) {
    if (errorMessage) {
      *errorMessage = Format("Failed to read UI settings from {}: {}.",
                             PathToString(dbPath), StringFromUtf8(dbError));
    }
    return false;
  }

  if (uiSettings.empty()) {
    return true;
  }

  std::unordered_map<std::string, String> params;
  for (const auto &[key, value] : uiSettings) {
    if (key.rfind(kUiSettingPrefix, 0) != 0) {
      continue;
    }
    const std::string name = key.substr(std::strlen(kUiSettingPrefix));
    if (!name.empty()) {
      params[name] = StringFromUtf8(value);
    }
  }
  if (!params.empty()) {
    ui_params_ = std::move(params);
  }
  return true;
}

bool Config::SaveToDatabase(String *errorMessage) const {
  const dispatch::path::Path dbPath = ActiveDatabasePath();
  const dispatch::path::Path dbDir = dbPath.parent_path();
  if (!dbDir.empty() && !dispatch::path::CreateDirectories(dbDir)) {
    if (errorMessage) {
      *errorMessage =
          Format("Failed to create config directory {}.", PathToString(dbDir));
    }
    return false;
  }

  std::string dbError;
  auto &db = AppDatabase::Get();
  if (!db.Open(dbPath, &dbError)) {
    if (errorMessage) {
      *errorMessage = Format("Failed to open {}: {}.", PathToString(dbPath),
                             StringFromUtf8(dbError));
    }
    return false;
  }

  std::vector<std::pair<std::string, std::string>> settings;
  settings.emplace_back(kSdkLibraryPathKey,
                        PathToString(sdk_init_.sdkLibraryPath).Utf8());
  settings.emplace_back(kSdkApiUrlKey, sdk_init_.sdkApiUrl.Utf8());
  settings.emplace_back(kWorkDirKey, PathToString(sdk_init_.workDir).Utf8());
  settings.emplace_back(kExtsDirKey, PathToString(sdk_init_.extsDir).Utf8());
  settings.emplace_back(kLogoPathKey, PathToString(sdk_init_.logoPath).Utf8());
  settings.emplace_back(kAutoUpdateKernelKey,
                        Format("{}", sdk_init_.autoUpdateKernel).Utf8());
  settings.emplace_back(kPortKey, Format("{}", sdk_init_.port).Utf8());
  settings.emplace_back(kDebugKey, BoolToString(sdk_init_.debug).Utf8());
  settings.emplace_back(kVerboseKey, BoolToString(sdk_init_.verbose).Utf8());
  settings.emplace_back(kApiKeyKey, sdk_init_.apiKey.Utf8());
  settings.emplace_back(kUserSigKey, sdk_init_.userSig.Utf8());

  std::vector<std::pair<std::string, String>> sortedParams(ui_params_.begin(),
                                                           ui_params_.end());
  std::sort(sortedParams.begin(), sortedParams.end(),
            [](const auto &left, const auto &right) {
              return left.first < right.first;
            });
  for (const auto &[name, value] : sortedParams) {
    if (!name.empty()) {
      settings.emplace_back(std::string(kUiSettingPrefix) + name, value.Utf8());
    }
  }

  if (!db.SetSettings(settings, &dbError)) {
    if (errorMessage) {
      *errorMessage = Format("Failed to save {}: {}.", PathToString(dbPath),
                             StringFromUtf8(dbError));
    }
    return false;
  }

  return true;
}

bool Config::MigrateXmlToDatabase(String *errorMessage) {
  const String path = PathToString(brostu_xml_path_);
  wxXmlDocument document;
  if (!document.Load(path.Wx())) {
    if (errorMessage) {
      *errorMessage = Format("Failed to load {}.", path);
    }
    return false;
  }

  const wxXmlNode *root = document.GetRoot();
  if (!root || root->GetName() != FromUtf8String(kRootNodeName)) {
    if (errorMessage) {
      *errorMessage = Format("Invalid brostu config file: {}.", path);
    }
    return false;
  }

  bool usedFallback = false;
  sdk_init_ = ReadFromXml(root, &usedFallback);
  ui_params_ = ReadUiParams(root);
  const dispatch::path::Path loadedSdkLibraryPath = sdk_init_.sdkLibraryPath;
  const dispatch::path::Path loadedWorkDir = sdk_init_.workDir;
  const dispatch::path::Path loadedExtsDir = sdk_init_.extsDir;
  const dispatch::path::Path loadedLogoPath = sdk_init_.logoPath;
  sdk_init_.sdkLibraryPath = ResolveSdkLibraryPath(loadedSdkLibraryPath);
  sdk_init_.workDir = ResolveWorkDir(loadedWorkDir);
  sdk_init_.extsDir = ResolveExtsDir(loadedExtsDir, sdk_init_.workDir);
  sdk_init_.logoPath = ResolveLogoPath(loadedLogoPath);
  (void)usedFallback;
  return SaveToDatabase(errorMessage);
}

dispatch::path::Path
Config::ResolveSdkLibraryPath(const dispatch::path::Path &path) const {
  if (path.empty()) {
    return brosdk_path_;
  }
  if (IsLegacySdkLibraryPath(path) || IsSelectableSdkLibraryPath(path)) {
    return brosdk_path_;
  }
#if defined(__APPLE__) && defined(BROSTU_DEBUG_BUILD)
  if (PathLooksInsideAppBundleMacOS(path)) {
    return brosdk_path_;
  }
#else
  if (PathLooksInsideAppBundleMacOS(path) && !PathExists(path)) {
    return brosdk_path_;
  }
#endif
  if (path.is_absolute()) {
    const dispatch::path::Path normalized = path.lexically_normal();
    return PathExists(normalized) ? normalized : brosdk_path_;
  }
  const dispatch::path::Path resolved = (root_dir_ / path).lexically_normal();
  return PathExists(resolved) ? resolved : brosdk_path_;
}

dispatch::path::Path
Config::ResolveWorkDir(const dispatch::path::Path &path) const {
  if (path.empty()) {
    return default_work_dir_;
  }
  if (PathLooksInsideAppBundleMacOS(path)) {
    return default_work_dir_;
  }
  if (path.is_absolute()) {
    return path.lexically_normal();
  }
  return (default_work_dir_.parent_path() / path).lexically_normal();
}

dispatch::path::Path
Config::ResolveExtsDir(const dispatch::path::Path &path,
                       const dispatch::path::Path &workDir) const {
  const dispatch::path::Path resolvedWorkDir = ResolveWorkDir(workDir);
  if (path.empty()) {
    return (resolvedWorkDir / "exts").lexically_normal();
  }
  if (PathLooksInsideAppBundleMacOS(path)) {
    return (resolvedWorkDir / "exts").lexically_normal();
  }
  if (path.is_absolute()) {
    return path.lexically_normal();
  }
  return (resolvedWorkDir / path).lexically_normal();
}

dispatch::path::Path
Config::ResolveLogoPath(const dispatch::path::Path &path) const {
  if (path.empty()) {
    return {};
  }
  if (path.is_absolute()) {
    return path.lexically_normal();
  }
  return (root_dir_ / path).lexically_normal();
}

dispatch::path::Path Config::ResolveRuntimeDatabasePath(
    const BroSDK::InitResponse &initResponse) const {
  dispatch::path::Path workDir =
      initResponse.workDir.empty() ? sdk_init_.workDir : initResponse.workDir;
  workDir = ResolveWorkDir(workDir);

  return (workDir / "data" / kDatabaseFileName).lexically_normal();
}

dispatch::path::Path Config::ActiveDatabasePath() const {
  return runtime_db_path_.empty() ? brostu_db_path_ : runtime_db_path_;
}

} // namespace brostu
