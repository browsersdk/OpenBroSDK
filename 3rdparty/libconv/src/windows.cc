#include <libconv.hpp>
#if defined(_WIN32)
#include <windows.h>
std::wstring IConv::ACPToWide(const std::string &s) {
  if (s.empty())
    return {};
  int needed =
      MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), nullptr, 0);
  if (needed <= 0)
    return {};
  std::wstring w;
  w.resize(needed);
  MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), &w[0], needed);
  return w;
}
std::string IConv::WideToACP(const std::wstring &s) {
  if (s.empty())
    return {};
  int needed = WideCharToMultiByte(CP_ACP, 0, s.data(), (int)s.size(), nullptr,
                                   0, nullptr, nullptr);
  if (needed <= 0)
    return {};
  std::string out;
  out.resize(needed);
  WideCharToMultiByte(CP_ACP, 0, s.data(), (int)s.size(), &out[0], needed,
                      nullptr, nullptr);
  return out;
}
std::string IConv::WideToUTF8(const std::wstring &w) {
  if (w.empty())
    return {};
  int needed = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr,
                                   0, nullptr, nullptr);
  if (needed <= 0)
    return {};
  std::string s;
  s.resize(needed);
  WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], needed,
                      nullptr, nullptr);
  return s;
}
std::wstring IConv::UTF16ToWide(const std::u16string &s) {
  auto u8string = UTF16ToUTF8(s);
  return UTF8ToWide(u8string);
}
std::wstring IConv::UTF8ToWide(const std::string &s) {
  if (s.empty())
    return {};
  // Prefer strict conversion (fail on invalid sequences), fall back to
  // best-effort replacement.
  int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(),
                                   (int)s.size(), nullptr, 0);
  if (needed > 0) {
    std::wstring w;
    w.resize(needed);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), (int)s.size(),
                        &w[0], needed);
    return w;
  }
  // fallback: allow replacement of invalid bytes
  needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  if (needed > 0) {
    std::wstring w;
    w.resize(needed);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], needed);
    return w;
  }
  return {};
}
#endif // defined(_WIN32)
