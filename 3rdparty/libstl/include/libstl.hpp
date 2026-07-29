#if !defined(__98022AF8_09A7_4690_9068_27312E11FC24__)
#define __98022AF8_09A7_4690_9068_27312E11FC24__

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <clocale>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <iostream>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <random>
#include <regex>
#include <set>
#include <shared_mutex>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

#include "container.hpp"
#include "cache.hpp"
#include <dispatch/path.hpp>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX 1
#endif
#if defined(max)
#undef max
#endif
#if defined(min)
#undef min
#endif
#endif

namespace stl {
using path = dispatch::path::Path;

constexpr std::uint32_t kMinSeed = 0x5F5E100;
constexpr std::uint32_t kMaxSeed = 0x3B9AC9FF;

struct DateTime {
  int year;
  int month;
  int day;
  int hour;
  int minute;
  int second;
  int millisecond;
  int microsecond;
};

class MainProc final {
public:
  using MainProcCb =
      std::function<void(const std::string &input, bool &exit_flag)>;

public:
  MainProc(const MainProcCb &callback);
  ~MainProc() = default;

private:
  void Proc();
  const MainProcCb callback_;
  MainProc(const MainProc &) = delete;
  MainProc &operator=(const MainProc &) = delete;
  void *operator new(size_t) = delete;
};

class Packet final {
public:
  using Key = uint32_t;
  using Value = std::string;
  using Map = std::map<Packet::Key, Packet::Value>;

public:
  Packet() = default;
  ~Packet() = default;
  void *operator new(size_t) = delete;
  void operator delete(void *) = delete;
  Packet(const Packet &) = delete;
  Packet &operator=(const Packet &) = delete;

public:
  bool Made(const std::map<Packet::Key, Packet::Value> &, std::string &) const;
  bool UnMade(const std::string &,
              std::map<Packet::Key, Packet::Value> &) const;
};
class Encrypt final {
public:
  static std::string MemadeDecode(const std::string &);
  static std::string MemadeEncode(const std::string &);
};

class Time final {
public:
  template <typename T = std::chrono::seconds> static time_t TimeStamp() {
    return std::chrono::duration_cast<T>(
               std::chrono::time_point_cast<T>(std::chrono::system_clock::now())
                   .time_since_epoch())
        .count();
  }

  static DateTime GetDateTime();
  static std::string GetISO8601Time();
};

class Seed final {
public:
  static constexpr std::uint32_t kMinSeed = 0x5F5E100;
  static constexpr std::uint32_t kMaxSeed = 0x3B9AC9FF;

  static std::uint32_t NumberToSeed(double value) {
    if (value == 0)
      return 0;
    if (std::isnan(value))
      return kMinSeed;
    if (value < 0)
      value = -value;
    value = std::floor(value);
    if (value < static_cast<double>(kMinSeed))
      value += static_cast<double>(kMinSeed);
    if (value > static_cast<double>(kMaxSeed))
      value -= static_cast<double>(kMaxSeed);
    return static_cast<std::uint32_t>(value);
  }

  template <typename T> static std::uint32_t NumberToSeed(T value) {
    static_assert(std::is_arithmetic<T>::value,
                  "NumberToSeed only supports arithmetic types");
    return NumberToSeed(static_cast<double>(value));
  }
  // Simple deterministic 64-bit hash (FNV-1a). Stable across runs/platforms.
  inline std::uint64_t HashString64(std::string_view sv) {
    constexpr std::uint64_t kOffset = 14695981039346656037ULL;
    constexpr std::uint64_t kPrime = 1099511628211ULL;
    std::uint64_t h = kOffset;
    for (const char c : sv) {
      h ^= static_cast<std::uint64_t>(static_cast<unsigned char>(c));
      h *= kPrime;
    }
    return h;
  }

  // Generate a deterministic arithmetic value of type T from input string.
  // Works for unsigned/signed integers and floating point types (float/double).
  template <typename T> inline T GenerateFromString(std::string_view sv) {
    static_assert(std::is_arithmetic_v<T>, "T must be arithmetic");
    const std::uint64_t h = HashString64(sv);

    if constexpr (std::is_integral_v<T>) {
      using UT = std::make_unsigned_t<T>;
      constexpr size_t bits = sizeof(UT) * 8;
      if constexpr (bits >= 64) {
        UT val = static_cast<UT>(h);
        return static_cast<T>(val);
      } else {
        const UT mask = (static_cast<UT>(1) << bits) - 1;
        UT val = static_cast<UT>(h & static_cast<std::uint64_t>(mask));
        return static_cast<T>(val);
      }
    } else if constexpr (std::is_floating_point_v<T>) {
      if constexpr (std::is_same_v<T, double>) {
        // Use top 53 bits for double mantissa to produce uniform in [0,1).
        constexpr int mantissa_bits = 53;
        std::uint64_t mant = h >> (64 - mantissa_bits);
        return static_cast<double>(mant) /
               static_cast<double>(std::uint64_t{1} << mantissa_bits);
      } else { // float
        constexpr int mantissa_bits = 24;
        std::uint64_t mant = h >> (64 - mantissa_bits);
        return static_cast<float>(mant) /
               static_cast<float>(std::uint32_t{1} << mantissa_bits);
      }
    } else {
      // Should not reach here because of static_assert.
      return T{};
    }
  }

  template <typename T> static T GetRandomValue(const T &a, const T &b) {
    std::random_device rd;
    std::mt19937 gen(rd());
    if constexpr (std::is_floating_point<T>::value) {
      std::uniform_real_distribution<> dis(static_cast<double>(a),
                                           static_cast<double>(b));
      return static_cast<T>(dis(gen));
    } else if constexpr (std::is_integral<T>::value) {
      std::uniform_int_distribution<T> dis(static_cast<T>(a),
                                           static_cast<T>(b));
      return dis(gen);
    }
    return T();
  }
  template <typename T>
  static T GetRandomValueSeed64(const T &a, const T &b, uint64_t seed) {
    std::mt19937_64 gen(seed);
    if constexpr (std::is_floating_point<T>::value) {
      std::uniform_real_distribution<double> dis(static_cast<double>(a),
                                                 static_cast<double>(b));
      return static_cast<T>(dis(gen));
    } else if constexpr (std::is_integral<T>::value) {
      std::uniform_int_distribution<T> dis(a, b);
      return dis(gen);
    }
    return T();
  }
  template <typename T>
  static T GetRandomValueSeed32(const T &a, const T &b, uint32_t seed) {
    std::mt19937 gen(seed);
    if constexpr (std::is_floating_point<T>::value) {
      std::uniform_real_distribution<double> dis(static_cast<double>(a),
                                                 static_cast<double>(b));
      return static_cast<T>(dis(gen));
    } else if constexpr (std::is_integral<T>::value) {
      std::uniform_int_distribution<T> dis(a, b);
      return dis(gen);
    }
    return T();
  }
};

class File final {
public:
};

class String final {
public:
};
class Utils final {
public:
  template <typename T>
  static std::optional<T> StringToIntegerInterval(const std::string &str) {
    if constexpr (!std::is_integral_v<T>)
      return std::nullopt;

    std::string_view sv(str);
    // trim leading/trailing whitespace
    size_t start = 0, end = sv.size();
    while (start < end && std::isspace(static_cast<unsigned char>(sv[start])))
      ++start;
    while (end > start && std::isspace(static_cast<unsigned char>(sv[end - 1])))
      --end;
    sv.remove_prefix(start);
    sv.remove_suffix(sv.size() - end);

    if (sv.empty())
      return std::nullopt;

    if constexpr (std::is_signed_v<T>) {
      long long tmp = 0;
      auto res = std::from_chars(sv.data(), sv.data() + sv.size(), tmp);
      if (res.ec != std::errc() || res.ptr != sv.data() + sv.size())
        return std::nullopt;
      if (tmp < static_cast<long long>(std::numeric_limits<T>::min()) ||
          tmp > static_cast<long long>(std::numeric_limits<T>::max()))
        return std::nullopt;
      return static_cast<T>(tmp);
    } else {
      unsigned long long tmp = 0;
      auto res = std::from_chars(sv.data(), sv.data() + sv.size(), tmp);
      if (res.ec != std::errc() || res.ptr != sv.data() + sv.size())
        return std::nullopt;
      if (tmp > static_cast<unsigned long long>(std::numeric_limits<T>::max()))
        return std::nullopt;
      return static_cast<T>(tmp);
    }
  }
  template <typename T>
  static T StringToInteger(const std::string &s, T def = {}) {
    auto v = StringToIntegerInterval<T>(s);
    return v ? *v : def;
  }
  static std::int32_t GetReqID();
  static bool ParseAddrUrl(const std::string &, std::string &, int &);
  static std::map<std::string, std::string> ParseCmdline(const std::string &,
                                                         const bool &);
  static std::string BinaryToHexString(const std::string &);
  static std::string HexStringToBinary(const std::string &);
  template <typename T = std::u16string>
  requires std::is_convertible_v<T, std::string> ||
           std::is_convertible_v<T, std::wstring> ||
           std::is_convertible_v<T, std::u8string> ||
           std::is_convertible_v<T, std::u16string> ||
           std::is_convertible_v<T, std::u32string>
  static bool CompareI(const T &a, const T &b) {
    return !ToLower<T>(a).compare(ToLower<T>(b));
  }
  static bool MakeFile(const path &);
  static bool MakeDirectory(const path &);
  static bool DirectoryExists(const stl::path &);
  static void EnumDirectory(const stl::path &, std::map<stl::path, stl::path> &,
                            std::map<stl::path, stl::path> &, const bool &);
  static bool FileExists(const path &);
  static bool RemoveDir(const stl::path &);
  static bool RemoveFile(const stl::path &);
  static bool WriteFile(const stl::path &, const std::string &,
                        const int &mode = static_cast<int>(std::ios::binary) |
                                          static_cast<int>(std::ios::out) |
                                          static_cast<int>(std::ios::trunc));
  static size_t FileSize(const path &);
  static std::string ReadFile(const stl::path &,
                              const int &mode = std::ios::in |
                                                std::ios::binary);
  static bool WriteFileAddto(const path &, const std::string &);
  template <typename T> static T ToLower(const T &input) {
    T result(input);
    std::transform(result.begin(), result.end(), result.begin(), ::tolower);
    return result;
  }
  template <typename T> static T ToUpper(const T &input) {
    T result(input);
    std::transform(result.begin(), result.end(), result.begin(), ::toupper);
    return result;
  }
  template <typename T,
            typename = std::enable_if_t<std::is_same_v<T, std::string> ||
                                        std::is_same_v<T, std::wstring>>>
  static std::vector<T> StringSplit(const T &input, const T &delim) {
    std::vector<T> result;
    if (input.empty())
      return result;
    if (delim.empty()) {
      result.emplace_back(input);
      return result;
    }

    using CharT = typename T::value_type;
    T escaped;
    escaped.reserve(delim.size() * 2);

    auto needs_escape = [](CharT c) -> bool {
      return c == static_cast<CharT>('.') || c == static_cast<CharT>('+') ||
             c == static_cast<CharT>('*') || c == static_cast<CharT>('?') ||
             c == static_cast<CharT>('[') || c == static_cast<CharT>('^') ||
             c == static_cast<CharT>('$') || c == static_cast<CharT>('(') ||
             c == static_cast<CharT>(')') || c == static_cast<CharT>('|') ||
             c == static_cast<CharT>('\\');
    };

    for (CharT c : delim) {
      if (needs_escape(c))
        escaped.push_back(static_cast<CharT>('\\'));
      escaped.push_back(c);
    }

    if constexpr (std::is_same_v<T, std::string>) {
      std::regex re(escaped);
      result = std::vector<std::string>{
          std::sregex_token_iterator(input.begin(), input.end(), re, -1),
          std::sregex_token_iterator()};
    } else {
      std::wregex re(escaped);
      result = std::vector<std::wstring>{
          std::wsregex_token_iterator(input.begin(), input.end(), re, -1),
          std::wsregex_token_iterator()};
    }

    return result;
  }
};

} // namespace stl

/// /*_ Memade®（新生™） _**/
/// /*_ Wed, 01 Apr 2026 21:16:51 GMT _**/
/// /*_____ https://www.skstu.com/ _____ **/
#endif ///__98022AF8_09A7_4690_9068_27312E11FC24__
