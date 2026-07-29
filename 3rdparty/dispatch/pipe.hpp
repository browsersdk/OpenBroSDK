#if !defined(__9411D64F_928D_4958_89A2_603259F337F4__)
#define __9411D64F_928D_4958_89A2_603259F337F4__

// ─────────────────────────────────────────────────────────────────────────────
// Platform headers
// ─────────────────────────────────────────────────────────────────────────────
#include <string>
#include <memory>
#include <mutex>
#include <atomic>
#include <thread>
#include <condition_variable>
#include <functional>
#include <vector>
#include <queue>
#include <map>
#include <tuple>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <cstdint>
#include <cassert>

#if defined(__OSWIN__)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <sddl.h>
#elif defined(__OSLINUX__) || defined(__OSMAC__) || defined(__OSAPPLE__)
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#else
#error "Unsupported platform: define __OSWIN__, __OSLINUX__, or __OSMAC__"
#endif

// ─────────────────────────────────────────────────────────────────────────────
// Protocol packet definition (self-contained; compatible with xs.h / structs.h)
// ─────────────────────────────────────────────────────────────────────────────
#pragma pack(push, 1)
struct PipeHead {
  uint32_t header_logo;     // magic = 0xFAC9C2D0
  uint32_t footer_logo;     // magic = 0xB4B4AAC1
  uint64_t server_identify; // opaque server id
  uint32_t command_code;    // caller-defined command
  uint32_t packet_size;     // total bytes including header
  uint32_t data_size;       // payload bytes
  uint32_t original_size;   // uncompressed payload bytes
  uint8_t zip_type;
  uint8_t encryption_type;
  char data[1]; // flexible array member (1-byte placeholder)
};
#pragma pack(pop)
using PPipeHead = PipeHead *;

static constexpr uint32_t kPipeHeaderLogo = 0xFAC9C2D0u;
static constexpr uint32_t kPipeFooterLogo = 0xB4B4AAC1u;
static constexpr size_t kPipeHeadFixedSize =
    sizeof(PipeHead) - sizeof(PipeHead::data); // header without the data[1]

// ─────────────────────────────────────────────────────────────────────────────
// Constants
// ─────────────────────────────────────────────────────────────────────────────
static constexpr int kPipePollTimeoutMs = 50; // non-blocking poll slice
static constexpr size_t kPipeReadBufferMax = 65536;
static constexpr std::time_t kPipeDefaultReconnectMs = 3000;
#if defined(__OSWIN__)
static constexpr const char *kPipeDefaultAddress = R"(\\.\pipe\xs_pipe_server)";
#else
static constexpr const char *kPipeDefaultAddress = "/tmp/xs_pipe_server.sock";
#endif

// ─────────────────────────────────────────────────────────────────────────────
// Types
// ─────────────────────────────────────────────────────────────────────────────
using tfPipeStatusType = int;
using tfPipeErrornoType = tfPipeStatusType;
using tfPipeCommandType = unsigned long;

// ─────────────────────────────────────────────────────────────────────────────
// Pipe class – supports Server and Client mode
// ─────────────────────────────────────────────────────────────────────────────
class Pipe {
public:
  // ── Role ──────────────────────────────────────────────────────────────────
  enum class Role { CLIENT = 0, SERVER = 1 };

  // ── Status ────────────────────────────────────────────────────────────────
  enum class Status : tfPipeStatusType {
    CONNFAILED = -0x04,
    RWERROR = -0x03,
    RDERROR = -0x02,
    POLLERROR = -0x01,
    UNKNOWN = 0x00,
    CONNECTING = 0x01,
    DISCONNECT = 0x02,
    READYED = 0x03,
    CLOSING = 0x04,
    CLOSED = 0x05,
  };

  // ── Config ────────────────────────────────────────────────────────────────
  class Config {
  public:
    inline Config() = default;
    inline ~Config() = default;
    inline void Release() const {
      delete this;
    }

    inline const std::string &Address() const {
      std::lock_guard<std::mutex> lk(mtx_);
      return address_;
    }
    inline void Address(const std::string &a) {
      std::lock_guard<std::mutex> lk(mtx_);
      address_ = a;
    }
    inline std::time_t ReconnectionIntervalMS() const {
      std::lock_guard<std::mutex> lk(mtx_);
      return reconnection_interval_ms_;
    }
    inline void ReconnectionIntervalMS(std::time_t ms) {
      std::lock_guard<std::mutex> lk(mtx_);
      reconnection_interval_ms_ = ms;
    }
    inline int MaxClients() const {
      std::lock_guard<std::mutex> lk(mtx_);
      return max_clients_;
    }
    inline void MaxClients(int n) {
      std::lock_guard<std::mutex> lk(mtx_);
      max_clients_ = n;
    }

  private:
    mutable std::mutex mtx_;
    std::string address_ = kPipeDefaultAddress;
    std::time_t reconnection_interval_ms_ = kPipeDefaultReconnectMs;
    int max_clients_ = 32;
  };

  // ── Callbacks ─────────────────────────────────────────────────────────────
  // message_cb  : called when a full packet is received
  //   server mode: client_id identifies which client sent the message
  //   client mode: client_id is always 0
  using tfMessageCb = std::function<void(
      uint64_t client_id, tfPipeCommandType cmd, const std::string &data,
      tfPipeCommandType &replyCmd, std::string &reply)>;
  using tfConnectedCb = std::function<void(
      uint64_t client_id, tfPipeCommandType &reqCmd, std::string &request)>;
  using tfDisconnectCb = std::function<void(uint64_t client_id)>;
  using tfErrorCb =
      std::function<void(tfPipeErrornoType eno, const char *estr)>;
  using tfReadyedCb = std::function<void()>;
  using tfWriteCb = std::function<void(PPipeHead head)>;

public:
  explicit inline Pipe(Role role = Role::CLIENT,
                       unsigned long long server_identify = 0);
  inline ~Pipe();
  inline void Release() const {
    delete this;
  }
  inline Pipe::Config *ConfigGet() const;

  // lifecycle
  inline bool Start();
  inline void Stop();

  // query
  inline bool Ready() const;
  inline Status StatusGet() const;
  inline Role RoleGet() const {
    return role_;
  }

  // send – server: broadcasts to all connected clients; client: sends to server
  inline bool Write(tfPipeCommandType cmd, const std::string &data);
  // server-only: send to a specific client by id
  inline bool WriteTo(uint64_t client_id, tfPipeCommandType cmd,
                      const std::string &data);

  // callbacks
  inline void RegisterMessageCb(const tfMessageCb &cb);
  inline void RegisterConnectedCb(const tfConnectedCb &cb);
  inline void RegisterDisconnectCb(const tfDisconnectCb &cb);
  inline void RegisterErrorCb(const tfErrorCb &cb);
  inline void RegisterReadyedCb(const tfReadyedCb &cb);
  inline void RegisterWriteCb(const tfWriteCb &cb);

private:
  // ── Internal per-connection state ─────────────────────────────────────────
  struct Connection {
    uint64_t id = 0;
#if defined(__OSWIN__)
    HANDLE handle = INVALID_HANDLE_VALUE;
#else
    int fd = -1;
#endif
    std::string recv_buf; // reassembly buffer
    std::queue<std::string> send_queue;
    std::mutex send_mtx;
    bool alive = false;
  };
  using ConnectionPtr = std::shared_ptr<Connection>;

  // ── helpers ───────────────────────────────────────────────────────────────
  template <typename TDur> inline std::time_t TimeStamp() const;

  inline void StatusSet(Status s);

  // packet encode / decode (protocol-compatible with original xs.h HEAD)
  inline void Packet(const std::string &in, tfPipeCommandType cmd,
                     uint64_t client_id, std::string &out) const;
  inline bool TryDrainPackets(ConnectionPtr &conn);

  // callbacks (called WITHOUT any lock held)
  inline void OnMessage(uint64_t cid, tfPipeCommandType cmd,
                        const std::string &data);
  inline void OnConnected(uint64_t cid);
  inline void OnDisconnect(uint64_t cid);
  inline void OnError(tfPipeErrornoType eno, const char *estr);
  inline void OnReadyed();

#if defined(__OSWIN__)
  // ── Windows Named Pipe implementation ─────────────────────────────────────
  inline bool ServerStartW();
  inline bool ClientStartW();
  inline void AcceptLoopW();
  inline void ConnLoopW(ConnectionPtr conn);
  inline void ClientLoopW();
  inline bool WriteToConnW(ConnectionPtr &conn, const std::string &pkt);

#else
  // ── POSIX Unix-domain Socket implementation ───────────────────────────────
  inline bool ServerStartP();
  inline bool ClientStartP();
  inline void AcceptLoopP();
  inline void ConnLoopP(ConnectionPtr conn);
  inline void ClientLoopP();
  inline bool WriteToConnP(ConnectionPtr &conn, const std::string &pkt);
#endif

  // ── connection registry (server mode) ─────────────────────────────────────
  inline void ConnAdd(ConnectionPtr conn);
  inline void ConnRemove(uint64_t id);
  inline ConnectionPtr ConnFind(uint64_t id) const;
  inline void ConnClear();

private:
  mutable std::mutex cb_mtx_;     // guards callbacks
  mutable std::mutex status_mtx_; // guards status_
  mutable std::mutex conn_mtx_;   // guards connections_

  Role role_;
  unsigned long long server_identify_;
  std::atomic_bool open_{false};
  Status status_ = Status::UNKNOWN;

  std::vector<std::thread> threads_;
  std::map<uint64_t, ConnectionPtr>
      connections_; // server: all clients; client: one entry (id=0)
  std::atomic<uint64_t> next_client_id_{1};

#if defined(__OSWIN__)
  // client-mode single connection
  HANDLE client_handle_ = INVALID_HANDLE_VALUE;
#else
  // server listen fd
  int listen_fd_ = -1;
#endif

  std::shared_ptr<Pipe::Config> config_ = std::make_shared<Pipe::Config>();

  // callbacks
  tfMessageCb message_cb_;
  tfConnectedCb connected_cb_;
  tfDisconnectCb disconnect_cb_;
  tfErrorCb error_cb_;
  tfReadyedCb readyed_cb_;
  tfWriteCb write_cb_;
};

// ═════════════════════════════════════════════════════════════════════════════
// Implementation
// ═════════════════════════════════════════════════════════════════════════════

inline Pipe::Pipe(Role role, unsigned long long server_identify)
    : role_(role), server_identify_(server_identify) {
}

inline Pipe::~Pipe() {
  Stop();
}

inline Pipe::Config *Pipe::ConfigGet() const {
  return config_.get();
}

inline Pipe::Status Pipe::StatusGet() const {
  std::lock_guard<std::mutex> lk(status_mtx_);
  return status_;
}

inline void Pipe::StatusSet(Status s) {
  std::lock_guard<std::mutex> lk(status_mtx_);
  status_ = s;
}

inline bool Pipe::Ready() const {
  return open_.load() && (StatusGet() == Status::READYED);
}

template <typename TDur> inline std::time_t Pipe::TimeStamp() const {
  return static_cast<std::time_t>(
      std::chrono::duration_cast<TDur>(
          std::chrono::system_clock::now().time_since_epoch())
          .count());
}

// ── Callbacks ─────────────────────────────────────────────────────────────
inline void Pipe::RegisterMessageCb(const tfMessageCb &cb) {
  std::lock_guard<std::mutex> lk(cb_mtx_);
  message_cb_ = cb;
}
inline void Pipe::RegisterConnectedCb(const tfConnectedCb &cb) {
  std::lock_guard<std::mutex> lk(cb_mtx_);
  connected_cb_ = cb;
}
inline void Pipe::RegisterDisconnectCb(const tfDisconnectCb &cb) {
  std::lock_guard<std::mutex> lk(cb_mtx_);
  disconnect_cb_ = cb;
}
inline void Pipe::RegisterErrorCb(const tfErrorCb &cb) {
  std::lock_guard<std::mutex> lk(cb_mtx_);
  error_cb_ = cb;
}
inline void Pipe::RegisterReadyedCb(const tfReadyedCb &cb) {
  std::lock_guard<std::mutex> lk(cb_mtx_);
  readyed_cb_ = cb;
}
inline void Pipe::RegisterWriteCb(const tfWriteCb &cb) {
  std::lock_guard<std::mutex> lk(cb_mtx_);
  write_cb_ = cb;
}

// ── Connection registry ────────────────────────────────────────────────────
inline void Pipe::ConnAdd(ConnectionPtr conn) {
  std::lock_guard<std::mutex> lk(conn_mtx_);
  connections_[conn->id] = conn;
}
inline void Pipe::ConnRemove(uint64_t id) {
  std::lock_guard<std::mutex> lk(conn_mtx_);
  connections_.erase(id);
}
inline Pipe::ConnectionPtr Pipe::ConnFind(uint64_t id) const {
  std::lock_guard<std::mutex> lk(conn_mtx_);
  auto it = connections_.find(id);
  return it != connections_.end() ? it->second : nullptr;
}
inline void Pipe::ConnClear() {
  std::lock_guard<std::mutex> lk(conn_mtx_);
  connections_.clear();
}

// ── On* events (lock-free, copy callbacks before invoking) ────────────────
inline void Pipe::OnMessage(uint64_t cid, tfPipeCommandType cmd,
                            const std::string &data) {
  tfMessageCb cb;
  {
    std::lock_guard<std::mutex> lk(cb_mtx_);
    cb = message_cb_;
  }
  if (!cb)
    return;
  tfPipeCommandType replyCmd = 0;
  std::string reply;
  cb(cid, cmd, data, replyCmd, reply);
  if (replyCmd > 0) {
    if (role_ == Role::SERVER)
      WriteTo(cid, replyCmd, reply);
    else
      Write(replyCmd, reply);
  }
}
inline void Pipe::OnConnected(uint64_t cid) {
  tfConnectedCb cb;
  {
    std::lock_guard<std::mutex> lk(cb_mtx_);
    cb = connected_cb_;
  }
  if (!cb)
    return;
  tfPipeCommandType reqCmd = 0;
  std::string request;
  cb(cid, reqCmd, request);
  if (reqCmd > 0) {
    if (role_ == Role::SERVER)
      WriteTo(cid, reqCmd, request);
    else
      Write(reqCmd, request);
  }
}
inline void Pipe::OnDisconnect(uint64_t cid) {
  tfDisconnectCb cb;
  {
    std::lock_guard<std::mutex> lk(cb_mtx_);
    cb = disconnect_cb_;
  }
  if (cb)
    cb(cid);
}
inline void Pipe::OnError(tfPipeErrornoType eno, const char *estr) {
  tfErrorCb cb;
  {
    std::lock_guard<std::mutex> lk(cb_mtx_);
    cb = error_cb_;
  }
  if (cb)
    cb(eno, estr);
}
inline void Pipe::OnReadyed() {
  tfReadyedCb cb;
  {
    std::lock_guard<std::mutex> lk(cb_mtx_);
    cb = readyed_cb_;
  }
  if (cb)
    cb();
}

// ── Packet encode ─────────────────────────────────────────────────────────
inline void Pipe::Packet(const std::string &in, tfPipeCommandType cmd,
                         uint64_t client_id, std::string &out) const {
  const size_t total = kPipeHeadFixedSize + in.size();
  out.resize(total, '\0');
  PPipeHead h = reinterpret_cast<PPipeHead>(out.data());
  h->header_logo = kPipeHeaderLogo;
  h->footer_logo = kPipeFooterLogo;
  h->server_identify = (role_ == Role::SERVER) ? client_id : server_identify_;
  h->command_code = static_cast<uint32_t>(cmd);
  h->packet_size = static_cast<uint32_t>(total);
  h->data_size = static_cast<uint32_t>(in.size());
  h->original_size = h->data_size;
  h->zip_type = 0;
  h->encryption_type = 0;
  if (!in.empty())
    std::memcpy(h->data, in.data(), in.size());
  // invoke write_cb if registered
  tfWriteCb wcb;
  {
    std::lock_guard<std::mutex> lk(cb_mtx_);
    wcb = write_cb_;
  }
  if (wcb)
    wcb(h);
}

// ── Packet drain from reassembly buffer ───────────────────────────────────
inline bool Pipe::TryDrainPackets(ConnectionPtr &conn) {
  bool had_packet = false;
  std::string &buf = conn->recv_buf;
  while (buf.size() >= kPipeHeadFixedSize) {
    PPipeHead h = reinterpret_cast<PPipeHead>(buf.data());
    // validate magic
    if (h->header_logo != kPipeHeaderLogo ||
        h->footer_logo != kPipeFooterLogo) {
      // corrupted stream – drop byte by byte to resync
      buf.erase(0, 1);
      continue;
    }
    const size_t expected = static_cast<size_t>(h->packet_size);
    if (expected < kPipeHeadFixedSize) {
      buf.erase(0, 1);
      continue;
    }
    if (buf.size() < expected)
      break; // wait for more data
    // full packet available
    const std::string payload(buf.data() + kPipeHeadFixedSize,
                              h->data_size < (expected - kPipeHeadFixedSize)
                                  ? h->data_size
                                  : (expected - kPipeHeadFixedSize));
    const auto cmd = static_cast<tfPipeCommandType>(h->command_code);
    buf.erase(0, expected);
    had_packet = true;
    OnMessage(conn->id, cmd, payload);
  }
  return had_packet;
}

// ── Write helpers ─────────────────────────────────────────────────────────
inline bool Pipe::Write(tfPipeCommandType cmd, const std::string &data) {
  if (role_ == Role::SERVER) {
    // broadcast to all
    std::vector<ConnectionPtr> snapshot;
    {
      std::lock_guard<std::mutex> lk(conn_mtx_);
      for (auto &kv : connections_)
        snapshot.push_back(kv.second);
    }
    bool ok = !snapshot.empty();
    for (auto &c : snapshot) {
      std::string pkt;
      Packet(data, cmd, c->id, pkt);
      std::lock_guard<std::mutex> lk(c->send_mtx);
      c->send_queue.push(pkt);
    }
    return ok;
  } else {
    auto conn = ConnFind(0);
    if (!conn || !conn->alive)
      return false;
    std::string pkt;
    Packet(data, cmd, 0, pkt);
    std::lock_guard<std::mutex> lk(conn->send_mtx);
    conn->send_queue.push(pkt);
    return true;
  }
}

inline bool Pipe::WriteTo(uint64_t client_id, tfPipeCommandType cmd,
                          const std::string &data) {
  auto conn = ConnFind(client_id);
  if (!conn || !conn->alive)
    return false;
  std::string pkt;
  Packet(data, cmd, client_id, pkt);
  std::lock_guard<std::mutex> lk(conn->send_mtx);
  conn->send_queue.push(pkt);
  return true;
}

// ─────────────────────────────────────────────────────────────────────────────
// ═══════════════  Windows Named Pipe implementation  ═════════════════════════
// ─────────────────────────────────────────────────────────────────────────────
#if defined(__OSWIN__)

inline bool Pipe::WriteToConnW(ConnectionPtr &conn, const std::string &pkt) {
  DWORD written = 0;
  return WriteFile(conn->handle, pkt.data(), static_cast<DWORD>(pkt.size()),
                   &written, nullptr) != FALSE;
}

inline void Pipe::ConnLoopW(ConnectionPtr conn) {
  // I/O loop for a single connected client (server-side)
  const DWORD RDBUF = static_cast<DWORD>(kPipeReadBufferMax);
  std::vector<char> tmp(RDBUF);
  while (open_.load() && conn->alive) {
    // flush send queue
    {
      std::string pkt;
      while (true) {
        {
          std::lock_guard<std::mutex> lk(conn->send_mtx);
          if (conn->send_queue.empty())
            break;
          pkt = conn->send_queue.front();
          conn->send_queue.pop();
        }
        WriteToConnW(conn, pkt);
      }
    }
    // read available bytes (non-blocking via PeekNamedPipe)
    DWORD avail = 0;
    if (!PeekNamedPipe(conn->handle, nullptr, 0, nullptr, &avail, nullptr)) {
      break; // pipe broken
    }
    if (avail > 0) {
      DWORD rd = 0;
      if (!ReadFile(conn->handle, tmp.data(), (std::min)(avail, RDBUF), &rd,
                    nullptr) ||
          rd == 0)
        break;
      conn->recv_buf.append(tmp.data(), rd);
      TryDrainPackets(conn);
    } else {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
  }
  conn->alive = false;
  CloseHandle(conn->handle);
  conn->handle = INVALID_HANDLE_VALUE;
  ConnRemove(conn->id);
  OnDisconnect(conn->id);
}

inline void Pipe::AcceptLoopW() {
  const std::string &addr = config_->Address();
  while (open_.load()) {
    HANDLE hPipe = CreateNamedPipeA(
        addr.c_str(), PIPE_ACCESS_DUPLEX,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, config_->MaxClients(),
        static_cast<DWORD>(kPipeReadBufferMax),
        static_cast<DWORD>(kPipeReadBufferMax), 0, nullptr);
    if (hPipe == INVALID_HANDLE_VALUE) {
      OnError(static_cast<tfPipeErrornoType>(GetLastError()),
              "CreateNamedPipe failed");
      std::this_thread::sleep_for(std::chrono::milliseconds(500));
      continue;
    }
    // wait for a client with a short-timeout check so we can Stop()
    OVERLAPPED ov{};
    ov.hEvent = CreateEvent(nullptr, TRUE, FALSE, nullptr);
    ConnectNamedPipe(hPipe, &ov);
    DWORD waitResult = WaitForSingleObject(ov.hEvent, 200);
    CloseHandle(ov.hEvent);
    if (!open_.load()) {
      CloseHandle(hPipe);
      break;
    }
    if (waitResult == WAIT_TIMEOUT) {
      // no client yet; keep listening on same handle
      DisconnectNamedPipe(hPipe);
      CloseHandle(hPipe);
      continue;
    }
    // client connected
    auto conn = std::make_shared<Connection>();
    conn->id = next_client_id_.fetch_add(1);
    conn->handle = hPipe;
    conn->alive = true;
    ConnAdd(conn);
    OnConnected(conn->id);
    threads_.emplace_back([this, conn]() mutable { ConnLoopW(conn); });
  }
}

inline bool Pipe::ServerStartW() {
  StatusSet(Status::CONNECTING);
  threads_.emplace_back([this]() { AcceptLoopW(); });
  StatusSet(Status::READYED);
  OnReadyed();
  return true;
}

inline void Pipe::ClientLoopW() {
  const std::string &addr = config_->Address();
  auto conn = std::make_shared<Connection>();
  conn->id = 0;
  conn->alive = false;
  ConnAdd(conn);

  std::time_t prev_try = 0;
  const DWORD RDBUF = static_cast<DWORD>(kPipeReadBufferMax);
  std::vector<char> tmp(RDBUF);

  while (open_.load()) {
    if (!conn->alive) {
      const std::time_t now = TimeStamp<std::chrono::milliseconds>();
      if (now - prev_try < config_->ReconnectionIntervalMS()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        continue;
      }
      prev_try = now;
      StatusSet(Status::CONNECTING);
      HANDLE h = CreateFileA(addr.c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                             nullptr, OPEN_EXISTING, 0, nullptr);
      if (h == INVALID_HANDLE_VALUE) {
        StatusSet(Status::CONNFAILED);
        OnError(static_cast<tfPipeErrornoType>(GetLastError()),
                "CreateFile failed");
        continue;
      }
      DWORD mode = PIPE_READMODE_BYTE;
      SetNamedPipeHandleState(h, &mode, nullptr, nullptr);
      conn->handle = h;
      conn->alive = true;
      StatusSet(Status::READYED);
      OnConnected(0);
      OnReadyed();
    }

    // flush send queue
    {
      std::string pkt;
      while (true) {
        {
          std::lock_guard<std::mutex> lk(conn->send_mtx);
          if (conn->send_queue.empty())
            break;
          pkt = conn->send_queue.front();
          conn->send_queue.pop();
        }
        if (!WriteToConnW(conn, pkt)) {
          conn->alive = false;
          break;
        }
      }
    }
    if (!conn->alive) {
      CloseHandle(conn->handle);
      conn->handle = INVALID_HANDLE_VALUE;
      StatusSet(Status::DISCONNECT);
      OnDisconnect(0);
      continue;
    }
    // read
    DWORD avail = 0;
    if (!PeekNamedPipe(conn->handle, nullptr, 0, nullptr, &avail, nullptr)) {
      conn->alive = false;
      CloseHandle(conn->handle);
      conn->handle = INVALID_HANDLE_VALUE;
      StatusSet(Status::DISCONNECT);
      OnDisconnect(0);
      continue;
    }
    if (avail > 0) {
      DWORD rd = 0;
      if (!ReadFile(conn->handle, tmp.data(), (std::min)(avail, RDBUF), &rd,
                    nullptr) ||
          rd == 0) {
        conn->alive = false;
        continue;
      }
      conn->recv_buf.append(tmp.data(), rd);
      TryDrainPackets(conn);
    } else {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
  }
  // cleanup
  if (conn->handle != INVALID_HANDLE_VALUE) {
    CloseHandle(conn->handle);
    conn->handle = INVALID_HANDLE_VALUE;
  }
  ConnRemove(0);
}

inline bool Pipe::ClientStartW() {
  threads_.emplace_back([this]() { ClientLoopW(); });
  return true;
}

// ─────────────────────────────────────────────────────────────────────────────
// ═══════════════  POSIX Unix-domain Socket implementation  ═══════════════════
// ─────────────────────────────────────────────────────────────────────────────
#else // POSIX

inline bool Pipe::WriteToConnP(ConnectionPtr &conn, const std::string &pkt) {
  const char *p = pkt.data();
  size_t left = pkt.size();
  while (left > 0) {
    ssize_t n = ::write(conn->fd, p, left);
    if (n < 0) {
      if (errno == EINTR)
        continue;
      return false;
    }
    p += n;
    left -= static_cast<size_t>(n);
  }
  return true;
}

inline void Pipe::ConnLoopP(ConnectionPtr conn) {
  char tmp[kPipeReadBufferMax];
  struct pollfd pfd{};
  pfd.fd = conn->fd;
  pfd.events = POLLIN | POLLOUT;

  while (open_.load() && conn->alive) {
    // check what to wait for
    bool has_send = false;
    {
      std::lock_guard<std::mutex> lk(conn->send_mtx);
      has_send = !conn->send_queue.empty();
    }
    pfd.events = POLLIN | (has_send ? POLLOUT : 0);

    int rc = ::poll(&pfd, 1, kPipePollTimeoutMs);
    if (rc < 0) {
      if (errno == EINTR)
        continue;
      break;
    }
    if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))
      break;

    // write
    if (pfd.revents & POLLOUT) {
      std::string pkt;
      {
        std::lock_guard<std::mutex> lk(conn->send_mtx);
        if (!conn->send_queue.empty()) {
          pkt = conn->send_queue.front();
          conn->send_queue.pop();
        }
      }
      if (!pkt.empty() && !WriteToConnP(conn, pkt))
        break;
    }
    // read
    if (pfd.revents & POLLIN) {
      ssize_t n = ::read(conn->fd, tmp, sizeof(tmp));
      if (n <= 0)
        break;
      conn->recv_buf.append(tmp, static_cast<size_t>(n));
      TryDrainPackets(conn);
    }
  }
  conn->alive = false;
  ::close(conn->fd);
  conn->fd = -1;
  ConnRemove(conn->id);
  OnDisconnect(conn->id);
}

inline void Pipe::AcceptLoopP() {
  const std::string &addr = config_->Address();
  listen_fd_ = ::socket(AF_UNIX, SOCK_STREAM, 0);
  if (listen_fd_ < 0) {
    OnError(errno, strerror(errno));
    return;
  }
  // non-blocking so Accept can respond to Stop()
  ::fcntl(listen_fd_, F_SETFL, ::fcntl(listen_fd_, F_GETFL, 0) | O_NONBLOCK);
  ::unlink(addr.c_str()); // remove stale socket file
  struct sockaddr_un sa{};
  sa.sun_family = AF_UNIX;
  std::strncpy(sa.sun_path, addr.c_str(), sizeof(sa.sun_path) - 1);
  if (::bind(listen_fd_, reinterpret_cast<struct sockaddr *>(&sa), sizeof(sa)) <
      0) {
    OnError(errno, strerror(errno));
    ::close(listen_fd_);
    listen_fd_ = -1;
    return;
  }
  ::chmod(addr.c_str(), 0600);
  if (::listen(listen_fd_, config_->MaxClients()) < 0) {
    OnError(errno, strerror(errno));
    ::close(listen_fd_);
    listen_fd_ = -1;
    return;
  }
  StatusSet(Status::READYED);
  OnReadyed();

  struct pollfd lfd{};
  lfd.fd = listen_fd_;
  lfd.events = POLLIN;
  while (open_.load()) {
    int rc = ::poll(&lfd, 1, kPipePollTimeoutMs);
    if (rc < 0) {
      if (errno == EINTR)
        continue;
      break;
    }
    if (!open_.load())
      break;
    if (!(lfd.revents & POLLIN))
      continue;
    int cfd = ::accept(listen_fd_, nullptr, nullptr);
    if (cfd < 0)
      continue;
    ::fcntl(cfd, F_SETFL,
            ::fcntl(cfd, F_GETFL, 0) & ~O_NONBLOCK); // blocking for conn loop
    auto conn = std::make_shared<Connection>();
    conn->id = next_client_id_.fetch_add(1);
    conn->fd = cfd;
    conn->alive = true;
    ConnAdd(conn);
    OnConnected(conn->id);
    threads_.emplace_back([this, conn]() mutable { ConnLoopP(conn); });
  }
  ::close(listen_fd_);
  listen_fd_ = -1;
  ::unlink(addr.c_str());
}

inline bool Pipe::ServerStartP() {
  StatusSet(Status::CONNECTING);
  threads_.emplace_back([this]() { AcceptLoopP(); });
  return true;
}

inline void Pipe::ClientLoopP() {
  const std::string &addr = config_->Address();
  auto conn = std::make_shared<Connection>();
  conn->id = 0;
  conn->alive = false;
  ConnAdd(conn);

  std::time_t prev_try = 0;
  char tmp[kPipeReadBufferMax];
  struct pollfd pfd{};

  while (open_.load()) {
    if (!conn->alive) {
      const std::time_t now = TimeStamp<std::chrono::milliseconds>();
      if (now - prev_try < config_->ReconnectionIntervalMS()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        continue;
      }
      prev_try = now;
      StatusSet(Status::CONNECTING);
      int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
      if (fd < 0) {
        OnError(errno, strerror(errno));
        continue;
      }
      struct sockaddr_un sa{};
      sa.sun_family = AF_UNIX;
      std::strncpy(sa.sun_path, addr.c_str(), sizeof(sa.sun_path) - 1);
      if (::connect(fd, reinterpret_cast<struct sockaddr *>(&sa), sizeof(sa)) <
          0) {
        ::close(fd);
        StatusSet(Status::CONNFAILED);
        OnError(errno, strerror(errno));
        continue;
      }
      // make blocking for simpler I/O
      ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL, 0) & ~O_NONBLOCK);
      conn->fd = fd;
      conn->alive = true;
      pfd.fd = fd;
      pfd.events = POLLIN | POLLOUT;
      StatusSet(Status::READYED);
      OnConnected(0);
      OnReadyed();
    }

    bool has_send = false;
    {
      std::lock_guard<std::mutex> lk(conn->send_mtx);
      has_send = !conn->send_queue.empty();
    }
    pfd.events = POLLIN | (has_send ? POLLOUT : 0);
    int rc = ::poll(&pfd, 1, kPipePollTimeoutMs);
    if (rc < 0) {
      if (errno == EINTR)
        continue;
      break;
    }
    if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
      conn->alive = false;
      ::close(conn->fd);
      conn->fd = -1;
      StatusSet(Status::DISCONNECT);
      OnDisconnect(0);
      continue;
    }
    if (pfd.revents & POLLOUT) {
      std::string pkt;
      {
        std::lock_guard<std::mutex> lk(conn->send_mtx);
        if (!conn->send_queue.empty()) {
          pkt = conn->send_queue.front();
          conn->send_queue.pop();
        }
      }
      if (!pkt.empty() && !WriteToConnP(conn, pkt)) {
        conn->alive = false;
        ::close(conn->fd);
        conn->fd = -1;
        StatusSet(Status::DISCONNECT);
        OnDisconnect(0);
        continue;
      }
    }
    if (pfd.revents & POLLIN) {
      ssize_t n = ::read(conn->fd, tmp, sizeof(tmp));
      if (n <= 0) {
        conn->alive = false;
        ::close(conn->fd);
        conn->fd = -1;
        StatusSet(Status::DISCONNECT);
        OnDisconnect(0);
        continue;
      }
      conn->recv_buf.append(tmp, static_cast<size_t>(n));
      TryDrainPackets(conn);
    }
  }
  if (conn->fd >= 0) {
    ::close(conn->fd);
    conn->fd = -1;
  }
  ConnRemove(0);
}

inline bool Pipe::ClientStartP() {
  threads_.emplace_back([this]() { ClientLoopP(); });
  return true;
}

#endif // platform

// ─────────────────────────────────────────────────────────────────────────────
// Start / Stop
// ─────────────────────────────────────────────────────────────────────────────
inline bool Pipe::Start() {
  if (open_.exchange(true))
    return true; // already started
#if defined(__OSWIN__)
  return (role_ == Role::SERVER) ? ServerStartW() : ClientStartW();
#else
  return (role_ == Role::SERVER) ? ServerStartP() : ClientStartP();
#endif
}

inline void Pipe::Stop() {
  if (!open_.exchange(false))
    return; // already stopped
  StatusSet(Status::CLOSING);
#if !defined(__OSWIN__)
  // wake up listen_fd_ poll by closing it
  if (listen_fd_ >= 0) {
    ::close(listen_fd_);
    listen_fd_ = -1;
  }
  // close all client fds
  {
    std::lock_guard<std::mutex> lk(conn_mtx_);
    for (auto &kv : connections_) {
      if (kv.second->fd >= 0) {
        ::close(kv.second->fd);
        kv.second->fd = -1;
      }
      kv.second->alive = false;
    }
  }
#else
  {
    std::lock_guard<std::mutex> lk(conn_mtx_);
    for (auto &kv : connections_) {
      if (kv.second->handle != INVALID_HANDLE_VALUE) {
        CancelIoEx(kv.second->handle, nullptr);
        CloseHandle(kv.second->handle);
        kv.second->handle = INVALID_HANDLE_VALUE;
      }
      kv.second->alive = false;
    }
  }
#endif
  for (auto &t : threads_) {
    if (t.joinable())
      t.join();
  }
  threads_.clear();
  ConnClear();
  StatusSet(Status::CLOSED);
}

/// /*_ Memade®（新生™） _**/
/// /*_ Thu, 20 Mar 2026 _**/
/// /*_____ https://www.skstu.com/ _____ **/
#endif ///__9411D64F_928D_4958_89A2_603259F337F4__
