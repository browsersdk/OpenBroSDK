#if !defined(__034477B4_E4FC_4864_A533_4123A4B83263__)
#define __034477B4_E4FC_4864_A533_4123A4B83263__
#include <string>
class IConv {
public:
  static std::u16string UTF8ToUTF16(const std::string &);
  static std::string UTF16ToUTF8(const std::u16string &);
  static std::u32string UTF16ToUTF32(const std::u16string &);
  static std::u16string UTF32ToUTF16(const std::u32string &);
  static std::u32string UTF8ToUTF32(const std::string &);
  static std::string UTF32ToUTF8(const std::u32string &);
#if defined(_WIN32)
  static std::wstring ACPToWide(const std::string &);
  static std::string WideToACP(const std::wstring &);
  static std::wstring UTF8ToWide(const std::string &);
  static std::wstring UTF16ToWide(const std::u16string &);
  static std::string WideToUTF8(const std::wstring &);
#endif
};

/// /*_ BroSDK®（辰链™） _**/
/// /*_ Wed, 04 Feb 2026 05:37:34 GMT _**/
/// /*_____ https://www.chenlian.com/ _____ **/
#endif ///__034477B4_E4FC_4864_A533_4123A4B83263__