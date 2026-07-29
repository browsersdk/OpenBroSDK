#include <libconv.hpp>
#include <utf8.h>
std::u16string IConv::UTF8ToUTF16(const std::string &s) {
  std::u16string result;
  if (s.empty())
    return result;
  try {
    result.reserve(s.size());
    utf8::utf8to16(s.begin(), s.end(), std::back_inserter(result));
  } catch (...) {
    return {};
  }
  return result;
}
std::string IConv::UTF16ToUTF8(const std::u16string &s) {
  std::string result;
  if (s.empty())
    return result;
  try {
    result.reserve(s.size() * 2);
    utf8::utf16to8(s.begin(), s.end(), std::back_inserter(result));
  } catch (...) {
    return {};
  }
  return result;
}
std::u32string IConv::UTF8ToUTF32(const std::string &s) {
  std::u32string result;
  try {
    result.reserve(s.size());
    utf8::utf8to32(s.begin(), s.end(), std::back_inserter(result));
  } catch (...) {
    return {};
  }
  return result;
}
std::string IConv::UTF32ToUTF8(const std::u32string &s) {
  std::string result;
  try {
    result.reserve(s.size());
    utf8::utf32to8(s.begin(), s.end(), std::back_inserter(result));
  } catch (...) {
    return {};
  }
  return result;
}
std::u32string IConv::UTF16ToUTF32(const std::u16string &s) {
  std::u32string result;
  if (s.empty())
    return result;
  std::string u8string = UTF16ToUTF8(s);
  if (u8string.empty())
    return {};
  try {
    result.reserve(s.size());
    utf8::utf8to32(u8string.begin(), u8string.end(),
                   std::back_inserter(result));
  } catch (...) {
    return {};
  }
  return result;
}
std::u16string IConv::UTF32ToUTF16(const std::u32string &s) {
  std::u16string result;
  if (s.empty())
    return result;
  try {
    std::string u8string;
    u8string.reserve(s.size() * 4);
    utf8::utf32to8(s.begin(), s.end(), std::back_inserter(u8string));
    if (u8string.empty())
      return {};
    result.reserve(u8string.size());
    utf8::utf8to16(u8string.begin(), u8string.end(),
                   std::back_inserter(result));
  } catch (...) {
    return {};
  }
  return result;
}
