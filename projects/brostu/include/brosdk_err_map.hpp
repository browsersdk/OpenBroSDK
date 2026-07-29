/* Generated compatibility table used by the BroSTU runtime log viewer. */
#pragma once

#include <cstddef>
#include <cstdint>

namespace brostu::brosdk_err_map {

struct Entry {
  std::int32_t code;
  const char *key;
  const char *message;
  const char *category;
};

inline constexpr Entry kEntries[] = {
    {10110, "CL_EVT_SDK_INIT", "sdk-init", "event"},
    {10111, "CL_EVT_SDK_INIT_SUCCESS", "sdk-init-success", "event"},
    {10112, "CL_EVT_SDK_INIT_FAILED", "sdk-init-failed", "event"},
    {10130, "CL_EVT_SDK_INFO", "sdk-info", "event"},
    {10131, "CL_EVT_SDK_INFO_SUCCESS", "sdk-info-success", "event"},
    {10132, "CL_EVT_SDK_INFO_FAILED", "sdk-info-failed", "event"},
    {10140, "CL_EVT_SDK_SHUTDOWN", "sdk-shutdown", "event"},
    {10141, "CL_EVT_SDK_SHUTDOWN_SUCCESS", "sdk-shutdown-success", "event"},
    {10142, "CL_EVT_SDK_SHUTDOWN_FAILED", "sdk-shutdown-failed", "event"},
    {10150, "CL_EVT_SDK_NETDIAG", "sdk-netdiag", "event"},
    {10151, "CL_EVT_SDK_NETDIAG_SUCCESS", "sdk-netdiag-success", "event"},
    {10152, "CL_EVT_SDK_NETDIAG_FAILED", "sdk-netdiag-failed", "event"},
    {10160, "CL_EVT_SDK_RUNTIME", "sdk-runtime", "event"},
    {10161, "CL_EVT_SDK_FATAL", "sdk-fatal", "event"},
    {10120, "CL_EVT_SDK_TOKEN_UPDATE", "sdk-token-update", "event"},
    {10121, "CL_EVT_SDK_TOKEN_UPDATE_SUCCESS", "sdk-token-update-success", "event"},
    {10122, "CL_EVT_SDK_TOKEN_UPDATE_FAILED", "sdk-token-update-failed", "event"},
    {10123, "CL_EVT_SDK_TOKEN_EXPIRE_WARNNING", "sdk-token-expire-warning", "event"},
    {10124, "CL_EVT_SDK_TOKEN_EXPIRED", "sdk-token-expired", "event"},
    {20110, "CL_EVT_BRO_OPEN", "browser-open", "event"},
    {20111, "CL_EVT_BRO_OPEN_SUCCESS", "browser-open-success", "event"},
    {20112, "CL_EVT_BRO_OPEN_FAILED", "browser-open-failed", "event"},
    {20115, "CL_EVT_BRO_INFO", "browser-info", "event"},
    {20116, "CL_EVT_BRO_INFO_SUCCESS", "browser-info-success", "event"},
    {20117, "CL_EVT_BRO_INFO_FAILED", "browser-info-failed", "event"},
    {20113, "CL_EVT_BRO_OPEN_TIMEOUT", "browser-open-timeout", "event"},
    {20140, "CL_EVT_BRO_CLOSE", "browser-close", "event"},
    {20141, "CL_EVT_BRO_CLOSE_SUCCESS", "browser-close-success", "event"},
    {20142, "CL_EVT_BRO_CLOSE_FAILED", "browser-close-failed", "event"},
    {20143, "CL_EVT_BRO_CLOSE_TIMEOUT", "browser-close-timeout", "event"},
    {20150, "CL_EVT_BRO_CLEANUP", "browser-cleanup", "event"},
    {20151, "CL_EVT_BRO_CLEANUP_SUCCESS", "browser-cleanup-success", "event"},
    {20152, "CL_EVT_BRO_CLEANUP_FAILED", "browser-cleanup-failed", "event"},
    {20210, "CL_EVT_BRO_ENV_CREATE", "browser-env-create", "event"},
    {20211, "CL_EVT_BRO_ENV_CREATE_SUCCESS", "browser-env-create-success", "event"},
    {20212, "CL_EVT_BRO_ENV_CREATE_FAILED", "browser-env-create-failed", "event"},
    {20220, "CL_EVT_BRO_ENV_UPDATE", "browser-env-update", "event"},
    {20221, "CL_EVT_BRO_ENV_UPDATE_SUCCESS", "browser-env-update-success", "event"},
    {20222, "CL_EVT_BRO_ENV_UPDATE_FAILED", "browser-env-update-failed", "event"},
    {20230, "CL_EVT_BRO_ENV_PAGE", "browser-env-page", "event"},
    {20231, "CL_EVT_BRO_ENV_PAGE_SUCCESS", "browser-env-page-success", "event"},
    {20232, "CL_EVT_BRO_ENV_PAGE_FAILED", "browser-env-page-failed", "event"},
    {20240, "CL_EVT_BRO_ENV_DESTROY", "browser-env-destroy", "event"},
    {20241, "CL_EVT_BRO_ENV_DESTROY_SUCCESS", "browser-env-destroy-success", "event"},
    {20242, "CL_EVT_BRO_ENV_DESTROY_FAILED", "browser-env-destroy-failed", "event"},
    {20250, "CL_EVT_BRO_ENV_INFO", "browser-env-info", "event"},
    {20251, "CL_EVT_BRO_ENV_INFO_SUCCESS", "browser-env-info-success", "event"},
    {20252, "CL_EVT_BRO_ENV_INFO_FAILED", "browser-env-info-failed", "event"},
    {20260, "CL_EVT_BRO_COOKIE_UPLOAD", "browser-cookie-upload", "event"},
    {20261, "CL_EVT_BRO_COOKIE_UPLOAD_SUCCESS", "browser-cookie-upload-success", "event"},
    {20262, "CL_EVT_BRO_COOKIE_UPLOAD_FAILED", "browser-cookie-upload-failed", "event"},
    {20265, "CL_EVT_BRO_COOKIE_DOWNLOAD", "browser-cookie-download", "event"},
    {20266, "CL_EVT_BRO_COOKIE_DOWNLOAD_SUCCESS", "browser-cookie-download-success", "event"},
    {20267, "CL_EVT_BRO_COOKIE_DOWNLOAD_FAILED", "browser-cookie-download-failed", "event"},
    {20268, "CL_EVT_BRO_COOKIE_UPDATE_CB", "browser-cookie-update-cb", "event"},
    {20270, "CL_EVT_BRO_STORAGE_UPLOAD", "browser-storage-upload", "event"},
    {20271, "CL_EVT_BRO_STORAGE_UPLOAD_SUCCESS", "browser-storage-upload-success", "event"},
    {20272, "CL_EVT_BRO_STORAGE_UPLOAD_FAILED", "browser-storage-upload-failed", "event"},
    {20275, "CL_EVT_BRO_STORAGE_DOWNLOAD", "browser-storage-download", "event"},
    {20276, "CL_EVT_BRO_STORAGE_DOWNLOAD_SUCCESS", "browser-storage-download-success", "event"},
    {20277, "CL_EVT_BRO_STORAGE_DOWNLOAD_FAILED", "browser-storage-download-failed", "event"},
    {20280, "CL_EVT_BRO_COOKIE_RESTORE", "browser-cookie-restore", "event"},
    {20281, "CL_EVT_BRO_COOKIE_RESTORE_SUCCESS", "browser-cookie-restore-success", "event"},
    {20282, "CL_EVT_BRO_COOKIE_RESTORE_FAILED", "browser-cookie-restore-failed", "event"},
    {20283, "CL_EVT_BRO_COOKIE_RESTORE_DEGRADED", "browser-cookie-restore-degraded", "event"},
    {20284, "CL_EVT_BRO_COOKIE_SNAPSHOT_SUCCESS", "browser-cookie-snapshot-success", "event"},
    {20285, "CL_EVT_BRO_COOKIE_SNAPSHOT_DEGRADED", "browser-cookie-snapshot-degraded", "event"},
    {20286, "CL_EVT_BRO_COOKIE_SNAPSHOT_FAILED", "browser-cookie-snapshot-failed", "event"},
    {20287, "CL_EVT_BRO_COOKIE_LOG_SPOOL_FAILED", "browser-cookie-log-spool-failed", "event"},
    {20288, "CL_EVT_BRO_COOKIE_LOG_REPLAY", "browser-cookie-log-replay", "event"},
    {20300, "CL_EVT_BRO_OSS", "browser-oss", "event"},
    {20301, "CL_EVT_BRO_OSS_INIT_SUCCESS", "browser-oss-init-success", "event"},
    {20302, "CL_EVT_BRO_OSS_INIT_FAILED", "browser-oss-init-failed", "event"},
    {20303, "CL_EVT_BRO_OSS_NOT_INITIALIZED", "browser-oss-not-initialized", "event"},
    {20304, "CL_EVT_BRO_OSS_TOKEN_UPDATED", "browser-oss-token-updated", "event"},
    {20305, "CL_EVT_BRO_OSS_NOTFOUND", "browser-oss-notfound", "event"},
    {20306, "CL_EVT_BRO_OSS_ERROR", "browser-oss-error", "event"},
    {20307, "CL_EVT_BRO_OSS_CACHE_HIT", "browser-oss-cache-hit", "event"},
    {20308, "CL_EVT_BRO_OSS_DOWNLOAD", "browser-oss-download", "event"},
    {20309, "CL_EVT_BRO_OSS_DOWNLOAD_SUCCESS", "browser-oss-download-success", "event"},
    {20310, "CL_EVT_BRO_OSS_DOWNLOAD_FAILED", "browser-oss-download-failed", "event"},
    {20311, "CL_EVT_BRO_OSS_UPLOAD", "browser-oss-upload", "event"},
    {20312, "CL_EVT_BRO_OSS_UPLOAD_SUCCESS", "browser-oss-upload-success", "event"},
    {20313, "CL_EVT_BRO_OSS_UPLOAD_FAILED", "browser-oss-upload-failed", "event"},
    {20350, "CL_EVT_BRO_INSTALL", "browser-install", "event"},
    {20351, "CL_EVT_BRO_INSTALL_PROGRESS", "browser-install-progress", "event"},
    {20352, "CL_EVT_BRO_INSTALL_SUCCESS", "browser-install-success", "event"},
    {20353, "CL_EVT_BRO_INSTALL_FAILED", "browser-install-failed", "event"},
    {20400, "CL_EVT_BRO_CORE", "browser-core", "event"},
    {20401, "CL_EVT_BRO_CORE_COUNT", "browser-core-count", "event"},
    {20402, "CL_EVT_BRO_CORE_NOTFOUND", "browser-core-notfound", "event"},
    {20403, "CL_EVT_BRO_CORE_DOWN_SUCCESS", "browser-core-down-success", "event"},
    {20404, "CL_EVT_BRO_CORE_DOWN_FAILED", "browser-core-down-failed", "event"},
    {20405, "CL_EVT_BRO_CORE_INSTALL_SUCCESS", "browser-core-install-success", "event"},
    {20406, "CL_EVT_BRO_CORE_INSTALL_FAILED", "browser-core-install-failed", "event"},
    {20407, "CL_EVT_BRO_CORE_INSTALL", "browser-core-install", "event"},
    {20500, "CL_EVT_BRO_EXTENSION", "browser-extension", "event"},
    {20501, "CL_EVT_BRO_EXTENSION_INSTALL_SUCCESS", "browser-extension-install-success", "event"},
    {20502, "CL_EVT_BRO_EXTENSION_INSTALL_FAILED", "browser-extension-install-failed", "event"},
    {20503, "CL_EVT_BRO_EXTENSION_DATA_INSTALL_SUCCESS", "browser-extension-data-install-success", "event"},
    {20504, "CL_EVT_BRO_EXTENSION_DATA_INSTALL_FAILED", "browser-extension-data-install-failed", "event"},
    {20511, "CL_EVT_BRO_EXTENSION_UNINSTALL_SUCCESS", "browser-extension-uninstall-success", "event"},
    {20512, "CL_EVT_BRO_EXTENSION_UNINSTALL_FAILED", "browser-extension-uninstall-failed", "event"},
    {20600, "CL_EVT_BRO_PROXY", "browser-proxy", "event"},
    {20601, "CL_EVT_BRO_PROXY_SUCCESS", "browser-proxy-success", "event"},
    {20602, "CL_EVT_BRO_PROXY_FAILED", "browser-proxy-failed", "event"},
    {20603, "CL_EVT_BRO_PROXY_DNS_RESOLVE_FAILED", "browser-proxy-dns-resolve-failed", "event"},
    {20604, "CL_EVT_BRO_PROXY_TCP_CONNECT_FAILED", "browser-proxy-tcp-connect-failed", "event"},
    {20605, "CL_EVT_BRO_PROXY_HTTP_CONNECT_REJECTED", "browser-proxy-http-connect-rejected", "event"},
    {20606, "CL_EVT_BRO_PROXY_SOCKS5_AUTH_FAILED", "browser-proxy-socks5-auth-failed", "event"},
    {20607, "CL_EVT_BRO_PROXY_SOCKS5_CONNECT_REJECTED", "browser-proxy-socks5-connect-rejected", "event"},
    {20608, "CL_EVT_BRO_PROXY_WRITE_FAILED", "browser-proxy-write-failed", "event"},
    {20609, "CL_EVT_BRO_PROXY_DEGRADED", "browser-proxy-degraded", "event"},
    {0, "CL_OK", "ok", "status"},
    {1, "CL_DONE", "done", "status"},
    {104, "CL_WBUSY", "resource busy", "warning"},
    {101, "CL_WDIRNOTEXIST", "directory does not exist", "warning"},
    {102, "CL_WBRWPROCEXITED", "browser process exited unexpectedly", "warning"},
    {103, "CL_WPROXYDEGRADED", "proxy failed; browser is running without proxy bridge", "warning"},
    {105, "CL_WCOOKIE_RESTORE_DEGRADED", "cookie restore or snapshot is degraded", "warning"},
    {106, "CL_WTRANSPORT_DEGRADED", "internal transport is degraded", "warning"},
    {107, "CL_WBRWALREADYRUNNING", "browser is already running", "warning"},
    {-3000, "CL_ENO", "internal system error", "error"},
    {-3001, "CL_EBUSY", "resource busy", "error"},
    {-3002, "CL_ETIMEOUT", "operation timeout", "error"},
    {-3003, "CL_EINVALID", "invalid argument", "error"},
    {-3004, "CL_ENOTFOUND", "not found", "error"},
    {-3005, "CL_EALREADY", "already exists", "error"},
    {-3006, "CL_ENOTSUPPORTED", "operation not supported", "error"},
    {-3007, "CL_EINTERNAL", "internal error", "error"},
    {-3008, "CL_ENOSPACE", "no space left", "error"},
    {-3009, "CL_EACCESS", "permission denied", "error"},
    {-3010, "CL_ECONFLICT", "resource conflict", "error"},
    {-3011, "CL_ERESOURCE", "insufficient resources", "error"},
    {-3012, "CL_ENOTINITIALIZED", "not initialized", "error"},
    {-3013, "CL_EOVERFLOW", "value overflow", "error"},
    {-3014, "CL_EFORMAT", "invalid format", "error"},
    {-3015, "CL_ECANCELED", "operation canceled", "error"},
    {-3016, "CL_ENOTIMPLEMENTED", "not implemented", "error"},
    {-3017, "CL_EDEADLINEEXCEEDED", "deadline exceeded", "error"},
    {-3018, "CL_EUNAUTHORIZED", "unauthorized", "error"},
    {-3019, "CL_EPORT_UNAVAILABLE", "port invalid or occupied", "error"},
    {-3020, "CL_ENOTSTARTED", "The system has not started.", "error"},
    {-3021, "CL_ESVCSTARTED", "service start failed", "error"},
    {-3022, "CL_EREQIDOVERFLOW", "Request ID overflow | exhausted", "error"},
    {-3023, "CL_EOSS_NOCLIENT", "OSS client not initialized", "error"},
    {-3024, "CL_EOSS_DOWNLOAD", "OSS download failed", "error"},
    {-3025, "CL_EOSS_UPLOAD", "OSS upload failed", "error"},
    {-3026, "CL_EOSS_AUTH", "OSS authorization failed", "error"},
    {-3027, "CL_EOSS_NOTFOUND", "OSS object not found", "error"},
    {-3028, "CL_ECOOKIE_RESTORE", "cookie restore failed", "error"},
    {-3029, "CL_ESTORAGE_RESTORE", "storage restore failed", "error"},
    {-3030, "CL_ENOCORERESOURCE", "no core resource available", "error"},
    {-3510, "CL_EOSS", "oss error", "error"},
    {-4000, "CL_ESDKAPI", "sdk api error", "error"},
    {-3500, "CL_EINTERNAL_ERROR", "system internal error", "error"},
    {-3501, "CL_EDECRYPT", "data decryption failed", "error"},
    {-3502, "CL_EHTTP_POST", "http post failed", "error"},
    {-3503, "CL_EBRW_INVALIDENVID", "invalid envId", "error"},
    {-3508, "CL_EINTERNAL_GENAPIREQ", "generate api request failed", "error"},
    {-3505, "CL_EBRW_PROCCRE", "create browser process failed", "error"},
    {-3504, "CL_EBRW_PROCKILL", "kill browser process failed", "error"},
    {-3506, "CL_EBRW_PROCEXITED", "browser process exited unexpectedly", "error"},
    {-3507, "CL_EBRW_NOTFOUND", "browser not found", "error"},
    {-3509, "CL_ETOKEN_INVALID", "token invalid", "error"},
    {-3511, "CL_EWORKDIR_INVALID", "work directory invalid", "error"},
    {-3512, "CL_ENETWORK", "network error", "error"},
    {-3513, "CL_EBROWSER", "browser error", "error"},
    {-3514, "CL_EBRWPROCEXITED", "browser process exception exited", "error"},
    {-3515, "CL_EJSENGINE", "js engine error", "error"},
    {-4094, "CL_EUNKNOWN", "unknown error", "error"},
};

inline constexpr std::size_t kEntryCount =
    sizeof(kEntries) / sizeof(kEntries[0]);

inline std::int64_t NormalizeCode(std::int64_t code) {
  if (code > 2147483647LL && code <= 4294967295LL) {
    return code - 4294967296LL;
  }
  return code;
}

inline const Entry *Find(std::int64_t code) {
  code = NormalizeCode(code);
  if (code < -2147483648LL || code > 2147483647LL) {
    return nullptr;
  }
  const auto normalized = static_cast<std::int32_t>(code);
  for (std::size_t i = 0; i < kEntryCount; ++i) {
    if (kEntries[i].code == normalized) {
      return &kEntries[i];
    }
  }
  return nullptr;
}

} // namespace brostu::brosdk_err_map
