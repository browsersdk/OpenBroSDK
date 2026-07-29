#if !defined(__3807EFD1_2002_44FB_8238_4DA9B8046152__)
#define __3807EFD1_2002_44FB_8238_4DA9B8046152__

#include <dispatch/path.hpp>

#include <deque>
#include <functional>

namespace brostu {

class BroSDK final {
public:
  enum class RequestType {
    Unknown,
    Init,
    UpdateToken,
    Info,
    BrowserInfo,
    NetworkDiagnostics,
    BrowserInstall,
    BrowserOpen,
    BrowserClose,
    BrowserCleanup,
    BrowserCommand,
    BrowserEnvCheck,
    CreateEnv,
    UpdateEnv,
    PageEnv,
    GetEnvInfo,
    DestroyEnv,
  };
  class IRequest {
  public:
    explicit IRequest(const RequestType &, const std::string &json);
    virtual ~IRequest();
    virtual RequestType GetType() const;
    virtual std::string Serialize() const = 0;

  protected:
    RequestType type_ = RequestType::Unknown;
    rapidjson::Document input_;
    rapidjson::Document output_;
  };

  class SDKInitRequest final : public IRequest {
  public:
    explicit SDKInitRequest(const std::string &json);

  public:
    std::string sdkApiUrl;
    dispatch::path::Path workDir;
    dispatch::path::Path extsDir;
    dispatch::path::Path logoPath;
    std::string apiKey;
    std::string userSig;
    int autoUpdateKernel = -1;
    uint16_t port = 65535;
    bool debug = false;
    bool verbose = false;

  private:
    void operator=(const SDKInitRequest &);

  protected:
    std::string Serialize() const override;
  };

  struct SDKInit final {
    dispatch::path::Path sdkLibraryPath;
    String sdkApiUrl;
    dispatch::path::Path workDir;
    dispatch::path::Path extsDir;
    dispatch::path::Path logoPath;
    String apiKey;
    String userSig;
    int autoUpdateKernel = -1;
    uint16_t port = 65535;
    bool debug = false;
    bool verbose = false;
  };

  struct InitResponse final {
    struct BrowserCore final {
      std::string type;
      std::string md5;
      int major = 0;
    };

    int32_t code = 0;
    String type;
    String message;
    String rawJson;
    String dataJson;
    std::string appId;
    dispatch::path::Path workDir;
    bool hasPort = false;
    uint16_t port = 0;
    std::vector<BrowserCore> brwSupportedCores;
    std::vector<BrowserCore> brwLoadedCores;
    std::vector<int> brwSupportedMajors;
  };

  struct Result final {
    bool ok = false;
    int32_t code = 0;
    String message;
    String response;
    InitResponse initResponse;
  };
  struct LogEvent final {
    sdk_log_type_t type = SDK_LOG_TYPE_UNKNOWN;
    String data;
  };
  using ResultHandler = std::function<void(const Result &)>;
  using LogHandler = std::function<void(const LogEvent &)>;

  static BroSDK &Get();

  BroSDK(const BroSDK &) = delete;
  BroSDK &operator=(const BroSDK &) = delete;

  bool Initialize(const SDKInit &init, Result *result);
  bool InitializeAsync(const SDKInit &init, Result *result);
  bool InitializeAsync(const SDKInit &init, ResultHandler handler,
                       Result *result);
  void ResetInitializationState();
  void Shutdown();
  bool IsInitialized() const;
  bool IsInitializing() const;
  InitResponse GetCachedInitResponse() const;
  String GetCachedInitResponseJson() const;
  std::vector<InitResponse::BrowserCore> GetSupportedBrowserCores() const;
  std::vector<InitResponse::BrowserCore> GetInstalledBrowserCores() const;
  std::vector<int> GetSupportedBrowserMajors() const;

  bool UpdateToken(const std::string &request, Result *result);
  bool Info(Result *result);
  bool BrowserInfo(Result *result);
  bool GetUserSig(const std::string &request, Result *result);
  bool NetworkDiagnostics(const std::string &request, Result *result);
  bool SystemProxyDiagnostics(Result *result);
  bool BrowserInstall(const std::string &request, Result *result);
  bool BrowserOpen(const std::string &request, Result *result);
  bool BrowserClose(const std::string &request, Result *result);
  bool BrowserCleanup(const std::string &request, Result *result);
  bool BrowserCommand(const std::string &request, Result *result);
  bool BrowserEnvCheck(const std::string &request, Result *result);
  bool CreateEnv(const std::string &request, Result *result);
  bool UpdateEnv(const std::string &request, Result *result);
  bool PageEnv(const std::string &request, Result *result);
  bool GetEnvInfo(const std::string &request, Result *result);
  bool DestroyEnv(const std::string &request, Result *result);
  bool GetCookieHistory(const std::string &request, Result *result);
  bool GetCookiesLocal(const std::string &request, Result *result);
  bool SetCookiesLocal(const std::string &request, Result *result);
  bool GetCookiesRemote(const std::string &request, Result *result);
  bool SetCookiesRemote(const std::string &request, Result *result);
  bool CheckCookiesHealth(const std::string &request, Result *result);
  bool RegisterResultCallback(sdk_result_cb_t cb, void *userData,
                              Result *result = nullptr);
  bool RegisterLogCallback(sdk_log_cb_t cb, Result *result = nullptr);
  bool RegisterCookiesStorageCallback(sdk_cookies_storage_cb_t cb,
                                      void *userData, Result *result = nullptr);
  void SetResultEventHandler(ResultHandler handler);
  void SetLogEventHandler(LogHandler handler);

  static std::string BuildInitJson(const SDKInit &init);
  static bool ParseInitResponseJson(const String &json,
                                    InitResponse *response,
                                    String *errorMessage = nullptr);
  static IRequest *GenRequestFromJson(const std::string &json);
  static bool IsErrorCode(int32_t code);
  static bool IsWarnCode(int32_t code);
  static bool IsOkCode(int32_t code);
  static bool IsDoneCode(int32_t code);
  static bool IsReqIdCode(int32_t code);
  static String ErrorName(int32_t code);
  static String ErrorString(int32_t code);
  static String EventName(int32_t code);

private:
  struct Fns {
    using sdk_init_cpp_t = int32_t(SDK_CALL *)(sdk_handle_t *);
    using sdk_init_t = int32_t(SDK_CALL *)(sdk_handle_t *, const char *,
                                           std::size_t, char **,
                                           std::size_t *);
    using sdk_init_async_t = int32_t(SDK_CALL *)(sdk_handle_t *, const char *,
                                                 std::size_t);
    using sdk_get_user_sig_t = int32_t(SDK_CALL *)(const char *, std::size_t,
                                                   char **, std::size_t *);
    using sdk_sync_json_t = int32_t(SDK_CALL *)(const char *, std::size_t,
                                                char **, std::size_t *);
    using sdk_register_log_cb_t = int32_t(SDK_CALL *)(sdk_log_cb_t);
    using sdk_free_t = void(SDK_CALL *)(void *);
    using sdk_error_name_t = const char *(SDK_CALL *)(int32_t);
    using sdk_error_string_t = const char *(SDK_CALL *)(int32_t);
    using sdk_event_name_t = const char *(SDK_CALL *)(int32_t);
    using sdk_is_code_t = bool(SDK_CALL *)(int32_t);

    sdk_init_cpp_t init_cpp = nullptr;
    sdk_init_t init = nullptr;
    sdk_init_async_t init_async = nullptr;
    sdk_get_user_sig_t get_user_sig = nullptr;
    sdk_sync_json_t cookies_health_check = nullptr;
    sdk_register_log_cb_t register_log_cb = nullptr;
    sdk_free_t free_fn = nullptr;
    sdk_error_name_t error_name = nullptr;
    sdk_error_string_t error_string = nullptr;
    sdk_event_name_t event_name = nullptr;
    sdk_is_code_t is_error = nullptr;
    sdk_is_code_t is_warn = nullptr;
    sdk_is_code_t is_reqid = nullptr;
    sdk_is_code_t is_ok = nullptr;
    sdk_is_code_t is_done = nullptr;

    bool valid() const {
      return init_cpp && init && init_async && register_log_cb && free_fn &&
             error_string && is_error && is_warn && is_reqid && is_ok &&
             is_done;
    }
  };

  BroSDK() = default;
  ~BroSDK() noexcept;

  bool LoadSdkLibrary(const dispatch::path::Path &path, Result *result);
  void ClearEventHandlers();
  void UnloadSdkLibrary();
  void UnloadSdkLibraryLocked();
  void *ResolveSdkSymbol(const char *name) const;
  void SDKFree(void *ptr) const;
  bool EnsureSdk(Result *result);
  bool ResolveInitUserSigForLoadedSdk(SDKInit *init, Result *result);
  bool RegisterNativeResultCallback(Result *result);
  bool RegisterNativeLogCallback(Result *result = nullptr);
  static void SDK_CALL NativeResultCallback(int32_t code, void *userData,
                                            const char *data, std::size_t len);
  static void SDK_CALL NativeLogCallback(sdk_log_type_t type, const char *data,
                                         std::size_t len);
  void OnNativeResult(int32_t code, const char *data, std::size_t len);
  void OnNativeLog(sdk_log_type_t type, const char *data, std::size_t len);
  bool FillCodeResult(int32_t code, const String &successMessage,
                      Result *result) const;
  bool FillBufferResult(int32_t code, char *responseData,
                        std::size_t responseLen, const String &successMessage,
                        Result *result) const;
  bool CallAsync(const std::string &request, Result *result,
                 int32_t (ISDK::*method)(const char *, std::size_t) const);
  bool CallSync(const std::string &request, Result *result,
                int32_t (ISDK::*method)(const char *, std::size_t, char **,
                                        std::size_t *) const);
  void CacheInitResponseLocked(const Result &result);
  void ClearCachedInitResponseLocked();
  void ResetInitializationStateLocked();

  ISDK *sdk_ = nullptr;
  void *sdk_library_ = nullptr;
  dispatch::path::Path sdk_library_path_;
  Fns fns_;
  bool initialized_ = false;
  bool initializing_ = false;
  InitResponse cachedInitResponse_;
  String cachedInitResponseJson_;
  mutable std::mutex mutex_;
  ResultHandler initResultHandler_;
  ResultHandler resultEventHandler_;
  LogHandler logEventHandler_;
  std::deque<LogEvent> cachedLogEvents_;
};

} // namespace brostu

/// /*_ Memade®（新生™） _**/
/// /*_ Sat, 25 Apr 2026 05:55:31 GMT _**/
/// /*_____ https://www.skstu.com/ _____ **/
#endif ///__3807EFD1_2002_44FB_8238_4DA9B8046152__
