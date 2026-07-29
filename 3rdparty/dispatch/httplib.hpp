#if !defined(__1628FC7D_089B_40CD_BCB3_61448BEF658F__)
#define __1628FC7D_089B_40CD_BCB3_61448BEF658F__

#define CPPHTTPLIB_ZSTD_SUPPORT 1
#define CPPHTTPLIB_ZLIB_SUPPORT 1
#define CPPHTTPLIB_OPENSSL_SUPPORT 1
#define CPPHTTPLIB_BROTLI_SUPPORT 1

// ── Prevent symbol interposition ──────────────────────────────────────────────
// brosdk.dylib and the host process both compile httplib as a header-only
// library. Without hidden visibility the macOS/Linux dynamic linker will
// interpose ALL httplib symbols with whichever definition was loaded first.
// Because the two compilations enable different feature flags (SSL, Brotli …)
// the in-memory layout of ClientImpl differs between them; running one
// compilation's function code on the other's object layout corrupts reads of
// members such as socket_requests_in_flight_, triggering the assertion:
//   "socket_requests_in_flight_ == 0 || socket_requests_are_from_thread_ == …"
// Marking every symbol defined in httplib.h as visibility("hidden") within
// this translation unit means the linker will NEVER export them from
// brosdk.dylib, so the dynamic resolver always calls the right copy.
// ─────────────────────────────────────────────────────────────────────────────
#if defined(__APPLE__)
#pragma GCC visibility push(hidden)
#include <httplib.h>
#pragma GCC visibility pop
#elif defined(__linux__) || defined(_WIN32) || defined(_WIN64)
#include <httplib.h>
#endif


/// /*_ BroSDK®（辰链™） _**/
/// /*_ Tue, 10 Feb 2026 04:11:25 GMT _**/
/// /*_____ https://www.chenlian.com/ _____ **/
#endif ///__1628FC7D_089B_40CD_BCB3_61448BEF658F__