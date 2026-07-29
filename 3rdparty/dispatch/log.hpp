#if !defined(__7C747C0E_BCB2_49F1_95EB_72A15E8BE616__)
#define __7C747C0E_BCB2_49F1_95EB_72A15E8BE616__
#include "libstl/include/libstl.hpp"
#include "libsys/include/libsys.hpp"

#define LOG_MODULE_ENABLE_FMT 1
#ifdef __OSWIN__
#pragma warning(disable : 4996)
#endif

#if LOG_MODULE_ENABLE_FMT
#include <fmt/format.h>
#endif /// LOG_MODULE_ENABLE_FMT

#include <spdlog/async.h>
#include <spdlog/details/null_mutex.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/sinks/daily_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

#if !LOG_MODULE_ENABLE_FMT
#if defined(__OSWIN__)
#include <format>
#endif
#endif

#define LOG_LEVEL_ERROR "ERROR"
#define LOG_LEVEL_INFO "INFO"
#define LOG_LEVEL_WARN "WARN"
#define LOG_LEVEL_TIME "TIME"

constexpr const unsigned char _XSLOG_MARK_[] = {
    0x5F, 0x5F, 0x5F, 0xE5, 0xAE, 0x89, 0xE5, 0x85, 0xA8, 0xE3, 0x80,
    0x81, 0xE7, 0xA8, 0xB3, 0xE5, 0xAE, 0x9A, 0xE3, 0x80, 0x81, 0xE5,
    0xA3, 0xB0, 0xE8, 0xAA, 0x89, 0x5F, 0x5F, 0x5F, 0x0D, 0x0A,
};

using LOG_SINK_CB = void (*)(const char *, size_t);
inline std::atomic<LOG_SINK_CB> __gspLogSink{nullptr};

static void LOG_SET_SINK(LOG_SINK_CB cb) {
  __gspLogSink.store(cb, std::memory_order_release);
}

static void LOG_EMIT_SINK(const std::string &data) {
  auto cb = __gspLogSink.load(std::memory_order_acquire);
  if (!cb || data.empty())
    return;
  static thread_local bool in_sink = false;
  if (in_sink)
    return;
  in_sink = true;
  cb(data.data(), data.size());
  in_sink = false;
}

namespace dispatch_log_detail {
inline std::mutex g_thread_pool_mtx;
inline std::shared_ptr<spdlog::details::thread_pool> g_thread_pool;
inline std::atomic<std::uint64_t> g_logger_seq{0};

static std::shared_ptr<spdlog::details::thread_pool> PrivateThreadPool() {
  std::lock_guard<std::mutex> lock(g_thread_pool_mtx);
  if (!g_thread_pool)
    g_thread_pool =
        std::make_shared<spdlog::details::thread_pool>(65536, 1);
  return g_thread_pool;
}

static bool ReleasePrivateThreadPoolIfIdle() {
  std::shared_ptr<spdlog::details::thread_pool> released;
  {
    std::lock_guard<std::mutex> lock(g_thread_pool_mtx);
    if (g_thread_pool && g_thread_pool.use_count() == 1)
      released.swap(g_thread_pool);
  }
  return static_cast<bool>(released);
}

static bool PrivateThreadPoolActive() {
  std::lock_guard<std::mutex> lock(g_thread_pool_mtx);
  return static_cast<bool>(g_thread_pool);
}

static std::tm LocalTime(std::time_t now_time) {
  std::tm local_time{};
#if defined(__OSWIN__)
  localtime_s(&local_time, &now_time);
#else
  localtime_r(&now_time, &local_time);
#endif
  return local_time;
}

static spdlog::filename_t ToSpdlogFilename(const stl::path &path) {
#if defined(_WIN32) && defined(SPDLOG_WCHAR_FILENAMES)
  return path.wstring();
#else
  return path.string();
#endif
}

static std::string LogPattern() {
  return "%Y/%m/%d %H:%M:%S/%e\t%v";
}

static std::string TimeString() {
  std::chrono::system_clock::time_point now =
      std::chrono::system_clock::now();
  std::time_t now_time = std::chrono::system_clock::to_time_t(now);
  std::chrono::milliseconds ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          now.time_since_epoch()) %
      1000;
  std::tm local_time = LocalTime(now_time);
  std::ostringstream oss;
  oss << std::put_time(&local_time, "%Y/%m/%d %H:%M:%S");
  oss << '/' << std::setw(3) << std::setfill('0') << ms.count() << "\t";
  return oss.str();
}

class CallbackSink final : public spdlog::sinks::base_sink<std::mutex> {
public:
  std::uint64_t PrepareFlush() {
    std::lock_guard<std::mutex> lock(flush_mtx_);
    return ++flush_requested_;
  }

  bool WaitForFlush(const std::uint64_t generation,
                    const std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lock(flush_mtx_);
    return flush_cv_.wait_for(lock, timeout, [&] {
      return flush_observed_ >= generation;
    });
  }

protected:
  void sink_it_(const spdlog::details::log_msg &msg) override {
    spdlog::memory_buf_t formatted;
    formatter_->format(msg, formatted);
    LOG_EMIT_SINK(std::string(formatted.data(), formatted.size()));
  }

  void flush_() override {
    {
      std::lock_guard<std::mutex> lock(flush_mtx_);
      flush_observed_ = flush_requested_;
    }
    flush_cv_.notify_all();
  }

private:
  std::mutex flush_mtx_;
  std::condition_variable flush_cv_;
  std::uint64_t flush_requested_ = 0;
  std::uint64_t flush_observed_ = 0;
};

static spdlog::file_event_handlers FileEventHandlers() {
  spdlog::file_event_handlers handlers;
  handlers.after_open = [](const spdlog::filename_t &, std::FILE *file) {
    if (!file)
      return;
    const long pos = std::ftell(file);
    if (pos > 0)
      return;
    const std::string line =
        dispatch_log_detail::TimeString() +
        std::string(reinterpret_cast<const char *>(&_XSLOG_MARK_[0]),
                    sizeof(_XSLOG_MARK_)) +
        "\r\n";
    std::fwrite(line.data(), 1, line.size(), file);
  };
  return handlers;
}
} // namespace dispatch_log_detail

class Log final {
public:
  enum class Mode : std::uint64_t {
    CONSOLE = 1,
    OUTFILE = CONSOLE << 1,
  };

public:
  Log(const stl::path &dir,
      const std::uint64_t &mode = static_cast<std::uint64_t>(Mode::CONSOLE),
      const std::string &file_name_pattern = {})
      : mode_(mode), logs_dir_(dir), file_name_pattern_(file_name_pattern),
        logger_name_("brosdk-local-" +
                     std::to_string(dispatch_log_detail::g_logger_seq.fetch_add(
                         1, std::memory_order_relaxed))) {
    thread_pool_ = dispatch_log_detail::PrivateThreadPool();

    if (!logs_dir_.empty()) {
      if (!stl::Utils::DirectoryExists(logs_dir_))
        stl::Utils::MakeDirectory(logs_dir_);
      if (!(mode_ & static_cast<std::uint64_t>(Mode::OUTFILE)))
        mode_ |= static_cast<std::uint64_t>(Mode::OUTFILE);
    }

    std::vector<spdlog::sink_ptr> sinks;

    if (mode_ & static_cast<std::uint64_t>(Mode::CONSOLE)) {
      auto console_sink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
      console_sink->set_pattern(dispatch_log_detail::LogPattern());
      sinks.push_back(console_sink);
    }

    if (mode_ & static_cast<std::uint64_t>(Mode::OUTFILE)) {
      try {
        const std::string pattern =
            file_name_pattern_.empty() ? "%Y%m%d.log" : file_name_pattern_;
        const stl::path file_pattern = logs_dir_ / pattern;
        auto file_sink = std::make_shared<
            spdlog::sinks::daily_file_format_sink_mt>(
            dispatch_log_detail::ToSpdlogFilename(file_pattern), 0, 0, false, 0,
            dispatch_log_detail::FileEventHandlers());
        file_sink->set_pattern(dispatch_log_detail::LogPattern());
        sinks.push_back(file_sink);
      } catch (const std::exception &ex) {
        std::cerr << "BroSDK log file sink init failed: " << ex.what()
                  << std::endl;
      }
    }

    callback_sink_ = std::make_shared<dispatch_log_detail::CallbackSink>();
    callback_sink_->set_pattern(dispatch_log_detail::LogPattern());
    sinks.push_back(callback_sink_);

    logger_ = std::make_shared<spdlog::async_logger>(
        logger_name_, sinks.begin(), sinks.end(), thread_pool_,
        spdlog::async_overflow_policy::block);
    logger_->set_level(spdlog::level::trace);
    // Keep flushing explicit. Per-message async flush requests can overtake the
    // barrier used by Flush() and make unregister/shutdown drains look complete
    // while older log records are still queued.
    logger_->flush_on(spdlog::level::off);
  }

  ~Log() {
    Flush();
    logger_.reset();
    callback_sink_.reset();
    thread_pool_.reset();
    dispatch_log_detail::ReleasePrivateThreadPoolIfIdle();
  }

public:
  void operator<<(const std::string &log_data) {
    auto logger = logger_;
    if (!logger || log_data.empty())
      return;
    logger->log(spdlog::source_loc{}, spdlog::level::info, "{}", log_data);
  }

  bool Empty() const {
    return true;
  }

  void Flush() {
    auto logger = logger_;
    auto callback_sink = callback_sink_;
    if (!logger)
      return;
    std::uint64_t generation = 0;
    if (callback_sink)
      generation = callback_sink->PrepareFlush();
    logger->flush();
    if (callback_sink)
      callback_sink->WaitForFlush(generation, std::chrono::seconds(10));
  }

  static void WriteImmediateFile(const stl::path &log_fpath,
                                 const std::string &data) {
    try {
      auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(
          dispatch_log_detail::ToSpdlogFilename(log_fpath), true);
      sink->set_pattern("%v");
      spdlog::logger logger("brosdk-immediate-file", sink);
      logger.log(spdlog::source_loc{}, spdlog::level::info, "{}", data);
      logger.flush();
    } catch (...) {
      stl::Utils::WriteFileAddto(log_fpath, data);
    }
  }

  static std::string Time() {
    return dispatch_log_detail::TimeString();
  }

private:
  std::uint64_t mode_;
  const stl::path logs_dir_;
  const std::string file_name_pattern_;
  const std::string logger_name_;
  std::shared_ptr<spdlog::details::thread_pool> thread_pool_;
  std::shared_ptr<spdlog::async_logger> logger_;
  std::shared_ptr<dispatch_log_detail::CallbackSink> callback_sink_;
};

inline std::mutex __gspLogMutex;
inline std::shared_ptr<Log> __gspLog = nullptr;

static std::shared_ptr<Log> LOG_GET_LOGGER() {
  std::lock_guard<std::mutex> lk(__gspLogMutex);
  return __gspLog;
}

/**/
#if LOG_MODULE_ENABLE_FMT
template <typename... T>
static void LOG(fmt::format_string<T...> fmt, T &&...args) {
  do {
    auto logger = LOG_GET_LOGGER();
    if (!logger)
      break;
    std::string s = fmt::vformat(fmt, fmt::make_format_args(args...));
    if (s.empty())
      break;
    *logger << s;
  } while (0);
}
template <typename... T>
static void LOG_OUTPUT(fmt::format_string<T...> fmt, T &&...args) {
  do {
    auto logger = LOG_GET_LOGGER();
    if (!logger)
      break;
    std::string s = fmt::vformat(fmt, fmt::make_format_args(args...));
    if (s.empty())
      break;
    *logger << s;
  } while (0);
}
template <typename... T>
static void LOG_INFO(fmt::format_string<T...> fmt, T &&...args) {
  do {
    auto logger = LOG_GET_LOGGER();
    if (!logger)
      break;
    std::string s = fmt::vformat(fmt, fmt::make_format_args(args...));
    if (s.empty())
      break;
    s.insert(0, "[INFO]=>");
    *logger << s;
  } while (0);
}

template <typename... T>
static void LOG_FATAL(fmt::format_string<T...> fmt, T &&...args) {
  do {
    auto logger = LOG_GET_LOGGER();
    if (!logger)
      break;
    std::string s = fmt::vformat(fmt, fmt::make_format_args(args...));
    if (s.empty())
      break;
    s.insert(0, "[FATAL ERROR]=>");
    *logger << s;
  } while (0);
}

template <typename... T>
static void LOG_FATAL(const stl::path &log_fpath, fmt::format_string<T...> fmt,
                      T &&...args) {
  do {
    std::string s = fmt::vformat(fmt, fmt::make_format_args(args...));
    if (s.empty())
      break;
    // s.insert(0, "");
    s.insert(0, Log::Time());
    s.append("\r\n");
    LOG_EMIT_SINK(s);
    Log::WriteImmediateFile(log_fpath, s);
  } while (0);
}
template <typename... T>
static void LOG_ERROR(fmt::format_string<T...> fmt, T &&...args) {
  do {
    auto logger = LOG_GET_LOGGER();
    if (!logger)
      break;
    std::string s = fmt::vformat(fmt, fmt::make_format_args(args...));
    if (s.empty())
      break;
    s.insert(0, "[ERROR]=>");
    *logger << s;
  } while (0);
}
template <typename... T>
static void LOG_WARN(fmt::format_string<T...> fmt, T &&...args) {
  do {
    auto logger = LOG_GET_LOGGER();
    if (!logger)
      break;
    std::string s = fmt::vformat(fmt, fmt::make_format_args(args...));
    if (s.empty())
      break;
    s.insert(0, "[WARN]=>");
    *logger << s;
  } while (0);
}
template <typename... T>
static void SDK_LOG(const std::string &level, const system_process_id_t &pid,
                    const std::string &mname, const std::string &errName,
                    const std::string &errStr, fmt::format_string<T...> fmt,
                    T &&...args) {
  do {
    auto logger = LOG_GET_LOGGER();
    if (!logger)
      break;
    std::string s = fmt::vformat(fmt, fmt::make_format_args(args...));
    s.insert(0, fmt::format("[{}][{}][{}][{}][{}] ", level, pid, mname, errName,
                            errStr));
    *logger << s;
  } while (0);
}
template <typename... T>
static void SDK_LOG_INFO(const system_process_id_t &pid,
                         const std::string &mname, fmt::format_string<T...> fmt,
                         T &&...args) {
  do {
    auto logger = LOG_GET_LOGGER();
    if (!logger)
      break;
    std::string s = fmt::vformat(fmt, fmt::make_format_args(args...));
    s.insert(0, fmt::format("[{}][{}][{}] ", LOG_LEVEL_INFO, pid, mname));
    *logger << s;
  } while (0);
}
template <typename... T>
static void SDK_LOG_TIME(const system_process_id_t &pid,
                         const std::string &mname,
                         const std::time_t &begin_time,
                         fmt::format_string<T...> fmt, T &&...args) {
  do {
    auto logger = LOG_GET_LOGGER();
    if (!logger)
      break;
    const std::time_t now_time =
        stl::Time::TimeStamp<std::chrono::milliseconds>();
    std::string s = fmt::vformat(fmt, fmt::make_format_args(args...));
    s.insert(0, fmt::format("[{}][{}][{}][{}ms] ", LOG_LEVEL_TIME, pid, mname,
                            now_time - begin_time));
    *logger << s;
  } while (0);
}
#else
static void LOG_OUTPUT(const std::string &data) {
  do {
    auto logger = LOG_GET_LOGGER();
    if (!logger)
      break;
    if (data.empty())
      break;
    *logger << data;
  } while (0);
}

template <class... _Types>
static void LOG_OUTPUT(const _STD wformat_string<_Types...> _Fmt,
                       _Types &&..._Args) {
  do {
    auto logger = LOG_GET_LOGGER();
    if (!logger)
      break;
    _STD wstring s = _STD vformat(_Fmt.get(), _STD make_wformat_args(_Args...));
    if (s.empty())
      break;
    *logger << std::string(s.begin(), s.end());
  } while (0);
}

template <class... _Types>
static void LOG_OUTPUT(const _STD format_string<_Types...> _Fmt,
                       _Types &&..._Args) {
  do {
    auto logger = LOG_GET_LOGGER();
    if (!logger)
      break;
    _STD wstring s = _STD vformat(_Fmt.get(), _STD make_wformat_args(_Args...));
    if (s.empty())
      break;
    *logger << std::string(s.begin(), s.end());
  } while (0);
}

#endif

#define LOG_INIT(logsDir)                                                      \
  do {                                                                         \
    std::shared_ptr<Log> __oldLog;                                             \
    {                                                                          \
      std::lock_guard<std::mutex> __lk(__gspLogMutex);                         \
      __oldLog.swap(__gspLog);                                                 \
      __gspLog = std::make_shared<Log>((logsDir));                             \
    }                                                                          \
    if (__oldLog)                                                              \
      __oldLog->Flush();                                                       \
  } while (0);

#define LOG_INIT_FILE(logsDir, fileNamePattern)                                \
  do {                                                                         \
    std::shared_ptr<Log> __oldLog;                                             \
    {                                                                          \
      std::lock_guard<std::mutex> __lk(__gspLogMutex);                         \
      __oldLog.swap(__gspLog);                                                 \
      __gspLog = std::make_shared<Log>(                                        \
          (logsDir), static_cast<std::uint64_t>(Log::Mode::CONSOLE),           \
          (fileNamePattern));                                                  \
    }                                                                          \
    if (__oldLog)                                                              \
      __oldLog->Flush();                                                       \
  } while (0);

#define LOG_UNINIT(...)                                                        \
  do {                                                                         \
    std::shared_ptr<Log> __oldLog;                                             \
    {                                                                          \
      std::lock_guard<std::mutex> __lk(__gspLogMutex);                         \
      __oldLog.swap(__gspLog);                                                 \
    }                                                                          \
    if (__oldLog)                                                              \
      __oldLog->Flush();                                                       \
    __oldLog.reset();                                                          \
    LOG_SET_SINK(nullptr);                                                     \
    dispatch_log_detail::ReleasePrivateThreadPoolIfIdle();                     \
  } while (0);

#define LOGOUT(s)                                                              \
  do {                                                                         \
    std::cout << Log::Time().append(s) << std::endl;                           \
  } while (0)

template <typename... T>
static void LOGOUTF(fmt::format_string<T...> fmt, T &&...args) {
  std::cout << Log::Time().append(
                   fmt::vformat(fmt, fmt::make_format_args(args...)))
            << std::endl;
}

/// /*_ Memade®（新生™） _**/
/// /*_ Sun, 29 Mar 2026 05:01:19 GMT _**/
/// /*_____ https://www.skstu.com/ _____ **/
#endif ///__7C747C0E_BCB2_49F1_95EB_72A15E8BE616__
