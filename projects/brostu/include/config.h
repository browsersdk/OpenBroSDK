#if !defined(__FA759F8F_FDB3_4EE0_A0AE_6035A1BEC7A9__)
#define __FA759F8F_FDB3_4EE0_A0AE_6035A1BEC7A9__

#include <dispatch/path.hpp>

#include <string>
#include <unordered_map>

namespace brostu {

class Config final {
public:
  static Config &Get();

  Config(const Config &) = delete;
  Config &operator=(const Config &) = delete;

  bool LoadOrCreate(String *errorMessage);
  bool Save(String *errorMessage);
  bool Save(const BroSDK::SDKInit &sdkInit, String *errorMessage);
  bool SaveUiParams(const std::unordered_map<std::string, String> &params,
                    String *errorMessage);
  bool OpenRuntimeDatabase(const BroSDK::InitResponse &initResponse,
                           String *errorMessage);

  BroSDK::SDKInit GetSDKInit() const;
  void SetSDKInit(const BroSDK::SDKInit &sdkInit);
  std::unordered_map<std::string, String> GetUiParams() const;

  dispatch::path::Path GetRootDir() const;
  dispatch::path::Path GetBrosdkPath() const;
  dispatch::path::Path GetConfigPath() const;

  static String PathToString(const dispatch::path::Path &path);
  static dispatch::path::Path StringToPath(const String &text);

private:
  Config();
  ~Config() = default;

  void InitDefaults();
  BroSDK::SDKInit ReadFromXml(const wxXmlNode *root, bool *usedFallback) const;
  bool LoadFromDatabase(String *errorMessage);
  bool LoadUiParamsFromDatabase(const dispatch::path::Path &dbPath,
                                String *errorMessage);
  bool SaveToDatabase(String *errorMessage) const;
  bool MigrateXmlToDatabase(String *errorMessage);
  dispatch::path::Path ResolveSdkLibraryPath(
      const dispatch::path::Path &path) const;
  dispatch::path::Path ResolveWorkDir(const dispatch::path::Path &path) const;
  dispatch::path::Path ResolveExtsDir(const dispatch::path::Path &path,
                                      const dispatch::path::Path &workDir) const;
  dispatch::path::Path ResolveLogoPath(const dispatch::path::Path &path) const;
  dispatch::path::Path ResolveRuntimeDatabasePath(
      const BroSDK::InitResponse &initResponse) const;
  dispatch::path::Path ActiveDatabasePath() const;

  mutable std::mutex mtx_;
  dispatch::path::Path root_dir_;
  dispatch::path::Path config_dir_;
  dispatch::path::Path brosdk_path_;
  dispatch::path::Path default_work_dir_;
  dispatch::path::Path default_exts_dir_;
  dispatch::path::Path brostu_xml_path_;
  dispatch::path::Path brostu_db_path_;
  dispatch::path::Path runtime_db_path_;
  BroSDK::SDKInit sdk_init_;
  std::unordered_map<std::string, String> ui_params_;
};

} // namespace brostu

/// /*_ Memade®（新生™） _**/
/// /*_ Sat, 25 Apr 2026 06:22:54 GMT _**/
/// /*_____ https://www.skstu.com/ _____ **/
#endif ///__FA759F8F_FDB3_4EE0_A0AE_6035A1BEC7A9__
