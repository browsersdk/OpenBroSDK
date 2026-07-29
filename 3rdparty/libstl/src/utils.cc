#include <libstl.hpp>
using namespace stl;
using namespace std::chrono;

std::int32_t Utils::GetReqID() {
  auto now = system_clock::now();
  auto us_total = duration_cast<microseconds>(now.time_since_epoch()).count();
  auto secs = duration_cast<seconds>(now.time_since_epoch()).count();

  std::time_t tt = static_cast<std::time_t>(secs);
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &tt);
#else
  localtime_r(&tt, &tm);
#endif

  // byte0: year+month+day+hour+minute+second (mod 256)
  int sum = (tm.tm_year + 1900) + (tm.tm_mon + 1) + tm.tm_mday + tm.tm_hour +
            tm.tm_min + tm.tm_sec;
  uint8_t b0 = static_cast<uint8_t>(sum & 0xFF);

  // bytes 1..3: microseconds within the second as 24-bit value (0..999999)
  uint32_t us_within_sec =
      static_cast<uint32_t>(us_total % 1'000'000); // 0..999999
  uint8_t b1 = static_cast<uint8_t>((us_within_sec >> 16) & 0xFF);
  uint8_t b2 = static_cast<uint8_t>((us_within_sec >> 8) & 0xFF);
  uint8_t b3 = static_cast<uint8_t>(us_within_sec & 0xFF);

  uint32_t packed =
      (static_cast<uint32_t>(b0) << 24) | (static_cast<uint32_t>(b1) << 16) |
      (static_cast<uint32_t>(b2) << 8) | static_cast<uint32_t>(b3);

  // ensure >= 0xFF
  if (packed < 0xFF)
    packed |= 0xFFu;

  // keep positive int32
  return static_cast<std::int32_t>(packed & 0x7FFFFFFFu);
}
#if 0
static std::int32_t GenerateRequestId(const std::int32_t& min = 0xFF, const std::int32_t& max = 0x7FFFFFFF);
std::int32_t Utils::GenerateRequestId(const std::int32_t& min, const std::int32_t& max) {
	const std::int32_t minv = std::max(min, static_cast<std::int32_t>(0xFF));
	const std::int32_t maxv = std::min(max, std::numeric_limits<std::int32_t>::max());
	if (minv > maxv)
		return minv;
	auto now = std::chrono::steady_clock::now().time_since_epoch();
	auto us = std::chrono::duration_cast<std::chrono::microseconds>(now).count();
	static std::atomic<std::uint32_t> counter{ 0 };
	std::uint32_t seq = counter.fetch_add(1, std::memory_order_relaxed);
	std::uint32_t ts_part = static_cast<std::uint32_t>(us) & 0x3FFF;   // 14 bit
	std::uint32_t seq_part = seq & 0x3FFFF; // 18 bit
	std::uint32_t raw = (ts_part << 18) | seq_part;
	std::uint32_t positive = raw & 0x7FFFFFFF;
	std::uint64_t range = static_cast<std::uint64_t>(maxv) - static_cast<std::uint64_t>(minv) + 1ULL;
	std::uint32_t mapped = static_cast<std::uint32_t>(static_cast<std::uint64_t>(positive) % range);
	return static_cast<std::int32_t>(static_cast<std::int64_t>(minv) + mapped);
}
#endif

bool Utils::ParseAddrUrl(const std::string &url, std::string &host, int &port) {
  const std::regex re(
      R"(^(?:(?:tcp|ws|wss|http|https)://)?(\[[0-9A-Fa-f:]+\]|[^:/\s]+):(\d+)(?:[/?#].*)?$)",
      std::regex::ECMAScript | std::regex::icase);
  std::smatch match;
  if (!std::regex_match(url, match, re))
    return false;
  host = match[1].str();
  // ipv6
  if (!host.empty() && host.front() == '[' && host.back() == ']')
    host = host.substr(1, host.size() - 2);
  long p = std::stol(match[2].str());
  if (p <= 0 || p > 65535)
    return false;
  port = static_cast<int>(p);
  return true;
}
std::map<std::string, std::string>
Utils::ParseCmdline(const std::string &cmdlineString,
                    const bool &remove_key_flag) {
  std::map<std::string, std::string> result;
  do {
    if (cmdlineString.empty())
      break;
    std::vector<std::string> parsers =
        StringSplit<std::string>(cmdlineString, " ");
    if (parsers.empty())
      break;
    for (size_t i = 0; i < parsers.size(); ++i) {
      if (parsers[i].empty())
        continue;
      std::string key, value;
      size_t equal = parsers[i].find('=');
      if (*parsers[i].begin() == '/') {
        key = parsers[i].substr(1, equal - 1);
      } else if (parsers[i].size() > 1 &&
                 (parsers[i][0] == '-' && parsers[i][1] == '-')) {
        if (remove_key_flag)
          key = parsers[i].substr(2, equal - 2);
        else
          key = parsers[i].substr(0, equal);
      } else if (i == 0) {
        key = parsers[i];
      } else {
        continue;
      }
      if (key.empty())
        continue;
      if (equal != std::string::npos) {
        value = parsers[i].substr(equal + 1, parsers[i].size());
      }
      result.emplace(key, value);
    }
  } while (0);
  return result;
}

std::string Utils::BinaryToHexString(const std::string &s) {
  std::ostringstream oss;
  for (char ch : s) {
    oss << std::hex << std::setw(2) << std::setfill('0')
        << static_cast<unsigned int>(static_cast<unsigned char>(ch));
  }
  return oss.str();
}
std::string Utils::HexStringToBinary(const std::string &s) {
  std::string result;
  if ((s.length() % 2) != 0)
    return result;
  result.reserve(s.length() / 2);
  for (std::size_t i = 0; i < s.length(); i += 2) {
    result.push_back(static_cast<char>(std::stoi(s.substr(i, 2), nullptr, 16)));
  }
  return result;
}
bool Utils::MakeFile(const path &path) {
  std::error_code ec;
  if (path.has_parent_path()) {
    dispatch::path::CreateDirectories(path.parent_path(), &ec);
    if (ec)
      return false;
  }
  std::ofstream ofs =
      dispatch::path::OpenOutput(path, std::ios::binary | std::ios::out |
                                           std::ios::trunc);
  if (!ofs) {
    ec = std::make_error_code(std::errc::io_error);
    return false;
  }
  return true;
}
bool Utils::MakeDirectory(const path &path) {
  bool result = false;
  std::error_code ec;
  do {
    if (path.empty())
      break;
    try {
      if (dispatch::path::Exists(path, &ec)) {
        result = !ec;
        break;
      }
      if (ec)
        break;
      result = dispatch::path::CreateDirectories(path.lexically_normal(), &ec);
    } catch (...) {
      result = false;
    }
  } while (0);
  return result;
}
bool Utils::DirectoryExists(const stl::path &input_path) {
  return dispatch::path::IsDirectory(input_path);
}
bool Utils::FileExists(const path &input_pathname) {
  if (input_pathname.empty())
    return false;
  return dispatch::path::IsRegularFile(input_pathname);
}

bool Utils::RemoveDir(const stl::path &dir) {
  bool result = false;
  try {
    do {
      if (!dispatch::path::IsDirectory(dir))
        break;
      result = dispatch::path::RemoveAll(dir) > 0;
    } while (0);
  } catch (...) {
    result = false;
  }
  return result;
}
bool Utils::RemoveFile(const stl::path &file) {
  bool result = false;
  try {
    do {
      if (file.empty())
        break;
      if (dispatch::path::IsDirectory(file))
        break;
      result = dispatch::path::Remove(file);
    } while (0);
  } catch (...) {
    result = false;
  }
  return result;
}

void Utils::EnumDirectory(const stl::path &input_path,
                          std::map<stl::path, stl::path> &dirs,
                          std::map<stl::path, stl::path> &files,
                          const bool &recursive) {
  if (!dispatch::path::IsDirectory(input_path))
    return;

  if (recursive) {
    for (const auto &entry :
         dispatch::path::RecursiveDirectoryIterator(input_path)) {
      stl::path relative_path =
          dispatch::path::Relative(entry.path(), input_path);
      stl::path full_path =
          (stl::path(input_path) / relative_path).lexically_normal();
      if (entry.is_directory()) {
        dirs.emplace(relative_path, full_path);
      } else {
        files.emplace(relative_path, full_path);
      }
    }
  } else {
    for (const auto &entry : dispatch::path::DirectoryIterator(input_path)) {
      stl::path relative_path =
          dispatch::path::Relative(entry.path(), input_path);
      stl::path full_path =
          (stl::path(input_path) / relative_path).lexically_normal();
      if (entry.is_directory()) {
        dirs.emplace(relative_path, full_path);
      } else {
        files.emplace(relative_path, full_path);
      }
    }
  }
}

bool Utils::WriteFile(const stl::path &file, const std::string &data,
                      const int &mode) {
  if (data.empty())
    return false;
  std::ofstream of =
      dispatch::path::OpenOutput(file,
                                 static_cast<std::ios_base::openmode>(mode));
  if (!of.is_open())
    return false;
  of.write(data.data(), static_cast<std::streamsize>(data.size()));
  if (!of.good()) {
    of.close();
    return false;
  }
  of.close();
  return of.good();
}
std::string Utils::ReadFile(const stl::path &file, const int &mode) {
  std::string result;
  std::ifstream of =
      dispatch::path::OpenInput(file,
                                static_cast<std::ios_base::openmode>(mode));
  if (!of.is_open())
    return result;
  of.seekg(0, of.end);
  size_t size = static_cast<size_t>(of.tellg());
  if (size > 0) {
    result.resize(size, 0x00);
    of.seekg(0, of.beg);
    of.read(&result[0], static_cast<long>(size));
  }
  of.close();
  return result;
}
bool Utils::WriteFileAddto(const path &file, const std::string &data) {
  return Utils::WriteFile(file, data,
                          static_cast<int>(std::ios::binary) |
                              static_cast<int>(std::ios::out) |
                              static_cast<int>(std::ios::app));
}
