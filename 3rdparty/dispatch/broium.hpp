#if !defined(__5E8FE5ED_075D_4376_80A7_313F619C3C88__)
#define __5E8FE5ED_075D_4376_80A7_313F619C3C88__
#include <algorithm>
#include <cctype>
#include <map>
#include <string>
#include <utility>
#include <vector>
namespace chromium {
// Platform
constexpr const char kBroiumSwitchFP_platform[] =
    "brofp-platform";  //!@ = "Win32","Linux x86_64","Linux
                       //! armv81","MacIntel","iPhone"
// DoNotTrack
constexpr const char kBroiumSwitchFP_dnt[] = "brofp-dnt";  //!@ //!@ =0,=1
// HardwareConcurrency
constexpr const char kBroiumSwitchFP_cpu[] = "brofp-cpu";  //!@ = 8
// DeviceMemory
constexpr const char kBroiumSwitchFP_mem[] = "brofp-mem";  //!@ = 16(GB)
// TimeZone
constexpr const char kBroiumSwitchFP_TimeZone[] =
    "brofp-tz";  //!@ = Asia/Shanghai
                 // Language
constexpr const char kBroiumSwitchFP_lang[] =
    "brofp-lang";  //!@ = zh-CN,zh,en-US,en
                   // v8 keys
constexpr const char kBroiumSwitchFP_v8_keys[] = "brofp-v8-keys";  //!@ =seed
constexpr const char kBroiumSwitchFP_fonts[] = "brofp-fonts";      //!@ =a,b,c,d
constexpr const char kBroiumSwitchFP_canvas[] = "brofp-canvas";    //!@ =seed
constexpr const char kBroiumSwitchFP_audio[] = "brofp-audio";      //!@ =seed
constexpr const char kBroiumSwitchFP_webgl[] = "brofp-webgl";      //!@ =seed
constexpr const char kBroiumSwitchFP_webgl_vendor[] = "brofp-webgl-vendor";
constexpr const char kBroiumSwitchFP_webgl_version[] = "brofp-webgl-version";
constexpr const char kBroiumSwitchFP_webgl_renderer[] = "brofp-webgl-renderer";
constexpr const char kBroiumSwitchFP_webrtc[] = "brofp-webrtc";
constexpr const char kBroiumSwitchFP_screen[] = "brofp-screen";  //!@ =1024,768
constexpr const char kBroiumSwitchFP_js[] = "brofp-js";          //!@ =js code

class Broium {
 public:
  explicit Broium(const std::string& chromium_command_line);
  ~Broium();

 public:
  std::string GetValue(const std::string& key) const {
    const auto it = chromium_command_line_map_.find(ToLower(key));
    return it != chromium_command_line_map_.end() ? it->second : std::string();
  }

 private:
  inline std::string ToLower(std::string value) const {
    for (auto& ch : value) {
      ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return value;
  }
  std::map<std::string, std::string> chromium_command_line_map_;
  void operator<<(const std::string& chromium_command_line);
};

Broium::Broium(const std::string& chromium_command_line) {
  *this << chromium_command_line;
}
Broium::~Broium() {}
void Broium::operator<<(const std::string& chromium_command_line) {
  chromium_command_line_map_.clear();
  if (chromium_command_line.empty()) {
    return;
  }
  auto starts_with = [](const std::string& value, const std::string& prefix) {
    return value.size() >= prefix.size() &&
           value.compare(0, prefix.size(), prefix) == 0;
  };
  auto tokenize = [](const std::string& command_line) {
    std::vector<std::string> tokens;
    std::string token;
    bool quoted = false;
    char quote = '\0';

    for (std::size_t i = 0; i < command_line.size(); ++i) {
      const char ch = command_line[i];
      if (quoted) {
        if (ch == '\\' && i + 1 < command_line.size() &&
            command_line[i + 1] == quote) {
          token.push_back(command_line[++i]);
          continue;
        }
        if (ch == quote) {
          quoted = false;
          quote = '\0';
          continue;
        }
        token.push_back(ch);
        continue;
      }

      if (ch == '"' || ch == '\'') {
        quoted = true;
        quote = ch;
        continue;
      }
      if (std::isspace(static_cast<unsigned char>(ch))) {
        if (!token.empty()) {
          tokens.push_back(std::move(token));
          token.clear();
        }
        continue;
      }
      token.push_back(ch);
    }
    if (!token.empty()) {
      tokens.push_back(std::move(token));
    }
    return tokens;
  };

  const std::vector<std::string> tokens = tokenize(chromium_command_line);
  for (std::size_t i = 0; i < tokens.size(); ++i) {
    const std::string& token = tokens[i];
    const std::string lower_token = ToLower(token);
    if (!starts_with(lower_token, "--brofp-")) {
      continue;
    }

    std::string key;
    std::string value;
    const std::size_t equal = token.find('=');
    if (equal == std::string::npos) {
      key = token.substr(2);
      if (i + 1 < tokens.size() && !starts_with(tokens[i + 1], "--")) {
        value = tokens[++i];
      }
    } else {
      key = token.substr(2, equal - 2);
      value = token.substr(equal + 1);
    }
    chromium_command_line_map_[ToLower(std::move(key))] = std::move(value);
  }
}
}  // namespace chromium

/// /*_ Memade®（新生™） _**/
/// /*_ Sat, 21 Mar 2026 23:33:10 GMT _**/
/// /*_____ https://www.skstu.com/ _____ **/
#endif  ///*__5E8FE5ED_075D_4376_80A7_313F619C3C88__*/
