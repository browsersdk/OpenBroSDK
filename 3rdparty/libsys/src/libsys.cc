#include <libsys.hpp>
#include <dispatch/rapidjson.hpp>
#include "egress_probe_executor.hpp"
void ISystem::WaitForEgressProbeIdle() {
  libsys::detail::GetEgressProbeExecutor().WaitForIdle();
}

bool ISystem::WaitForEgressProbeIdle(uint32_t timeout_ms) {
  return libsys::detail::GetEgressProbeExecutor().WaitForIdleFor(
      std::chrono::milliseconds(timeout_ms));
}

stl::path ISystem::GetCurrentProcessDir() {
  return ISystem::GetCurrentProcessPath().parent_path();
}
stl::path ISystem::GetDllDir(void *t) {
  return ISystem::GetDllPath(t).parent_path();
}
stl::path ISystem::GetDllName(void *t) {
  return ISystem::GetDllPath(t).stem();
}
system_process_id_t ISystem::GetCurrentProcID() {
  return static_cast<system_process_id_t>(::getpid());
}

const char *ISystem::GPUVendorToString(GPUVendor vendor) {
  switch (vendor) {
  case GPUVendor::AMD:
    return "amd";
  case GPUVendor::Apple:
    return "apple";
  case GPUVendor::Intel:
    return "intel";
  case GPUVendor::NVIDIA:
    return "nvidia";
  case GPUVendor::Qualcomm:
    return "qualcomm";
  default:
    return "unknown";
  }
}

ISystem::GPUVendor ISystem::GetGPUVendor() {
  const auto devices = GetGPUInfo();
  for (const auto &device : devices) {
    if (device.primary)
      return device.vendor;
  }
  return devices.empty() ? GPUVendor::Unknown : devices.front().vendor;
}

namespace {
std::string CompactProcessName(std::string name) {
  for (char &ch : name) {
    if (ch == ';' || ch == ',' || ch == '\r' || ch == '\n' || ch == '\t')
      ch = ' ';
  }
  const auto begin = name.find_first_not_of(' ');
  if (begin == std::string::npos)
    return "unknown";
  const auto end = name.find_last_not_of(' ');
  name = name.substr(begin, end - begin + 1);
  return name.empty() ? "unknown" : name;
}
} // namespace

std::string ISystem::ListProcessesToJsonString() {
  const auto processes = ISystem::ListProcesses();
  rapidjson::Document doc(rapidjson::Type::kObjectType);
  auto &allocator = doc.GetAllocator();

  rapidjson::Value items(rapidjson::Type::kArrayType);
  for (const auto &process : processes) {
    rapidjson::Value item(rapidjson::Type::kObjectType);
    RAPIDJSON_ADDMEMBER_INT64(
        item, std::string("pid"),
        static_cast<std::int64_t>(process.pid), allocator);
    RAPIDJSON_ADDMEMBER_INT64(
        item, std::string("parentPid"),
        static_cast<std::int64_t>(process.parent_pid), allocator);
    RAPIDJSON_ADDMEMBER_STRING(item, std::string("name"), process.name,
                               allocator);
    RAPIDJSON_ADDMEMBER_STRING(item, std::string("executablePath"),
                               process.executable_path, allocator);
    RAPIDJSON_ADDMEMBER_STRING(item, std::string("commandLine"),
                               process.command_line, allocator);
    RAPIDJSON_ADDMEMBER_STRING(item, std::string("user"), process.user,
                               allocator);
    RAPIDJSON_ADDMEMBER_BOOL(item, std::string("currentUser"),
                             process.current_user, allocator);
    RAPIDJSON_ADDMEMBER_BOOL(item, std::string("accessible"),
                             process.accessible, allocator);
    items.PushBack(item.Move(), allocator);
  }

  RAPIDJSON_ADDMEMBER_UINT64(doc, std::string("count"),
                             static_cast<std::uint64_t>(processes.size()),
                             allocator);
  RAPIDJSON_ADDMEMBER_OBJECT(doc, std::string("processes"), items, allocator);
  return Json::toString(doc);
}

std::string ISystem::ListProcessesToString() {
  const auto processes = ISystem::ListProcesses();
  std::string out = "!" + std::to_string(processes.size()) + ";";
  for (const auto &process : processes) {
    out += CompactProcessName(process.name);
    out += ",";
    out += std::to_string(static_cast<std::int64_t>(process.pid));
    out += ";";
  }
  return out;
}

ISystem::ChromeDevPipe::ChromeDevPipe() {
#if defined(__OSWIN__)
  // Assign to member variables.  The original code accidentally DECLARED
  // new local variables with the same names (HANDLE write_cmd = ...) which
  // shadowed the struct members and left them uninitialised (0xCDCDCDCD in
  // MSVC debug builds).  CloseHandle(0xCDCDCDCD) crashed with
  // ERROR_INVALID_HANDLE every time Close() was called on a browser that
  // had not yet reached Open() (e.g. interrupted during BootInternal).
  write_cmd = INVALID_HANDLE_VALUE;
  read_resp = INVALID_HANDLE_VALUE;
#else
  write_cmd_fd = -1;
  read_resp_fd = -1;
#endif
}
bool ISystem::ChromeDevPipe::Valid() const {
#if defined(__OSWIN__)
  return write_cmd != INVALID_HANDLE_VALUE && read_resp != INVALID_HANDLE_VALUE;
#else
  return write_cmd_fd >= 0 && read_resp_fd >= 0;
#endif
}
void ISystem::ChromeDevPipe::Close() {
#if defined(__OSWIN__)
  if (write_cmd != INVALID_HANDLE_VALUE) {
    CloseHandle(write_cmd);
    write_cmd = INVALID_HANDLE_VALUE;
  }
  if (read_resp != INVALID_HANDLE_VALUE) {
    CloseHandle(read_resp);
    read_resp = INVALID_HANDLE_VALUE;
  }
#else
  if (write_cmd_fd >= 0) {
    ::close(write_cmd_fd);
    write_cmd_fd = -1;
  }
  if (read_resp_fd >= 0) {
    ::close(read_resp_fd);
    read_resp_fd = -1;
  }
#endif
}
/*
// ── Network environment interrogation ────────────────────────────────────
  struct NetEnvInfo {

    // ── Network interface ───────────────────────────────────────────────
    struct InterfaceInfo {
      std::string name;          // "eth0", "en0", "Ethernet"
      std::string friendly_name; // Windows-friendly display name
      std::string ipv4;          // "192.168.1.100"
      std::string ipv4_cidr;     // "192.168.1.100/24"
      std::string ipv6;          // first global/link-local IPv6 addr
      std::string mac;           // "aa:bb:cc:dd:ee:ff"
      std::string netmask;       // "255.255.255.0"
      std::string broadcast;     // "192.168.1.255"
      uint32_t mtu = 0;
      bool is_up = false;
      bool is_loopback = false;
      bool is_wireless = false;
      bool is_tun = false; // TUN/TAP virtual device
      bool is_vpn = false; // PPP / VPN virtual device
    };
    std::vector<InterfaceInfo> interfaces;
    std::string egress_interface;     // interface used for default route
    std::string egress_ip;            // local IP on that interface
    std::string default_gateway_ipv4; // "192.168.1.1"
    std::string default_gateway_ipv6;
    std::vector<std::string> dns_servers;

    // ── System proxy settings ───────────────────────────────────────────
    struct ProxyInfo {
      enum class Type { None, HTTP, HTTPS, SOCKS4, SOCKS5, PAC, AutoDetect };
      Type type = Type::None;
      std::string type_str;
      std::string host;
      uint16_t port = 0;
      std::string pac_url;
      bool auto_detect = false;
      std::vector<std::string> bypass_list;
    };
    ProxyInfo proxy;

    // ── TUN / VPN detection ─────────────────────────────────────────────
    struct TunVpnInfo {
      bool tun_active = false;
      bool vpn_active = false;
      std::vector<std::string> tun_ifaces; // "utun0", "tun0", …
      std::vector<std::string> vpn_ifaces; // "ppp0", …
      std::string provider_name;           // VPN provider if detectable
    };
    TunVpnInfo tun_vpn;

    // ── Overall connection classification ───────────────────────────────
    enum class ConnType { Direct, Proxy, TUN, VPN, Unknown };
    ConnType connection_type = ConnType::Unknown;
    std::string connection_type_str;

    // ── System locale / timezone / language ────────────────────────────
    struct LocaleInfo {
      std::string timezone_name;  // "Asia/Shanghai", "America/New_York"
      std::string timezone_abbr;  // "CST", "PST"
      int utc_offset_sec = 0;     // seconds east of UTC (+28800 = +08:00)
      std::string utc_offset_str; // "+08:00"
      std::string language;       // "zh-CN", "en-US"
      std::string locale;         // "zh_CN.UTF-8", "en_US.UTF-8"
      std::string country_code;   // "CN", "US"
    };
    LocaleInfo locale;

    // ── TCP/IP stack parameters (egress interface) ──────────────────────
    struct TcpStackInfo {
      uint32_t recv_window_size = 0; // initial receive window (bytes)
      uint32_t send_buffer_size = 0; // send buffer / write window (bytes)
      uint32_t max_window_size = 0;  // max window after scaling
      uint32_t window_scale = 0;     // window scale exponent
      uint32_t mss = 0;              // typical MSS (bytes)
      uint32_t default_ttl = 0;      // IP TTL
      bool window_scaling = false;   // RFC 1323 window scaling
      bool sack_enabled = false;     // Selective ACK
      bool timestamps = false;       // RFC 1323 timestamps
      bool ecn_enabled = false;      // Explicit Congestion Notification
      uint32_t keepalive_time_sec = 0;
      uint32_t keepalive_intvl_sec = 0;
      uint8_t keepalive_probes = 0;
    };
    TcpStackInfo tcp_stack;

    // ── TLS fingerprint (JA3 / JA4) ────────────────────────────────────
    // Derived from the platform TLS stack configuration (SChannel /
    // SecureTransport / OpenSSL). Represents what a ClientHello from this OS
    // would look like.
    struct TlsFpInfo {
      std::string ja3_str;                 // raw JA3 input string
      std::string ja3;                     // MD5(ja3_str) hex
      std::string ja4;                     // JA4 fingerprint string
      uint16_t tls_version_max = 0;        // 0x0304=TLS1.3, 0x0303=TLS1.2, …
      std::string tls_version_str;         // "TLS 1.3"
      std::vector<uint16_t> cipher_suites; // IANA codes offered
      std::vector<uint16_t> extensions;    // extension type IDs in order
      std::vector<uint16_t> groups;        // supported_groups / curves
      std::vector<uint8_t> ec_point_fmts;  // EC point formats
      std::vector<std::string> alpn;       // ALPN protocols
    };
    TlsFpInfo tls_fp;
  };
*/
std::string ISystem::GetNetEnvironmentToJsonString() {
  std::string result;
  auto sysNetEnvInfo = ISystem::GetNetEnvironment();
  rapidjson::Document doc(rapidjson::Type::kObjectType);
  auto &allocator = doc.GetAllocator();

  rapidjson::Value networkInterface(rapidjson::Type::kArrayType);
  for (const auto &it : sysNetEnvInfo.interfaces) {
    rapidjson::Value obj(rapidjson::Type::kObjectType);
    RAPIDJSON_ADDMEMBER_STRING(obj, std::string("name"), it.name, allocator);
    RAPIDJSON_ADDMEMBER_STRING(obj, std::string("friendlyName"),
                               it.friendly_name, allocator);
    RAPIDJSON_ADDMEMBER_STRING(obj, std::string("ipv4"), it.ipv4, allocator);
    RAPIDJSON_ADDMEMBER_STRING(obj, std::string("ipv4Cidr"), it.ipv4_cidr,
                               allocator);
    RAPIDJSON_ADDMEMBER_STRING(obj, std::string("ipv6"), it.ipv6, allocator);
    RAPIDJSON_ADDMEMBER_STRING(obj, std::string("mac"), it.mac, allocator);
    RAPIDJSON_ADDMEMBER_STRING(obj, std::string("netMask"), it.netmask,
                               allocator);
    RAPIDJSON_ADDMEMBER_STRING(obj, std::string("broadcast"), it.broadcast,
                               allocator);
    RAPIDJSON_ADDMEMBER_UINT(obj, std::string("mtu"), it.mtu, allocator);
    RAPIDJSON_ADDMEMBER_BOOL(obj, std::string("isUp"), it.is_up, allocator);
    RAPIDJSON_ADDMEMBER_BOOL(obj, std::string("isLoopback"), it.is_loopback,
                             allocator);
    RAPIDJSON_ADDMEMBER_BOOL(obj, std::string("isWireless"), it.is_wireless,
                             allocator);
    RAPIDJSON_ADDMEMBER_BOOL(obj, std::string("isTUN"), it.is_tun, allocator);
    RAPIDJSON_ADDMEMBER_BOOL(obj, std::string("isVPN"), it.is_vpn, allocator);
    networkInterface.PushBack(obj.Move(), allocator);
  }
  RAPIDJSON_ADDMEMBER_OBJECT(doc, std::string("networkInterface"),
                             networkInterface, allocator);

  RAPIDJSON_ADDMEMBER_STRING(doc, std::string("egressInterface"),
                             sysNetEnvInfo.egress_interface, allocator);
  RAPIDJSON_ADDMEMBER_STRING(doc, std::string("egressIp"),
                             sysNetEnvInfo.egress_ip, allocator);
  RAPIDJSON_ADDMEMBER_STRING(doc, std::string("defaultGatewayIpv4"),
                             sysNetEnvInfo.default_gateway_ipv4, allocator);
  RAPIDJSON_ADDMEMBER_STRING(doc, std::string("defaultGatewayIpv6"),
                             sysNetEnvInfo.default_gateway_ipv6, allocator);

  rapidjson::Value dnsServers(rapidjson::Type::kArrayType);
  for (const auto &it : sysNetEnvInfo.dns_servers) {
    dnsServers.PushBack(
        rapidjson::Value().SetString(it.c_str(), allocator).Move(), allocator);
  }

  RAPIDJSON_ADDMEMBER_OBJECT(doc, std::string("dnsServers"), dnsServers,
                             allocator);

  rapidjson::Value proxyInfo(rapidjson::Type::kObjectType);
  RAPIDJSON_ADDMEMBER_STRING(proxyInfo, std::string("type"),
                             sysNetEnvInfo.proxy.type_str, allocator);
  RAPIDJSON_ADDMEMBER_STRING(proxyInfo, std::string("host"),
                             sysNetEnvInfo.proxy.host, allocator);
  RAPIDJSON_ADDMEMBER_UINT(proxyInfo, std::string("port"),
                           sysNetEnvInfo.proxy.port, allocator);
  RAPIDJSON_ADDMEMBER_STRING(proxyInfo, std::string("pacUrl"),
                             sysNetEnvInfo.proxy.pac_url, allocator);
  RAPIDJSON_ADDMEMBER_BOOL(proxyInfo, std::string("autoDetect"),
                           sysNetEnvInfo.proxy.auto_detect, allocator);
  RAPIDJSON_ADDMEMBER_BOOL(proxyInfo, std::string("detectionKnown"),
                           sysNetEnvInfo.proxy.detection_known, allocator);
  rapidjson::Value proxyInfo_bypass_list(rapidjson::Type::kArrayType);
  for (const auto &it : sysNetEnvInfo.proxy.bypass_list) {
    proxyInfo_bypass_list.PushBack(
        rapidjson::Value().SetString(it.c_str(), allocator).Move(), allocator);
  }
  RAPIDJSON_ADDMEMBER_OBJECT(proxyInfo, std::string("bypassList"),
                             proxyInfo_bypass_list, allocator);

  RAPIDJSON_ADDMEMBER_OBJECT(doc, std::string("proxyInfo"), proxyInfo,
                             allocator);

  rapidjson::Value tunVpnInfo(rapidjson::Type::kObjectType);
  RAPIDJSON_ADDMEMBER_BOOL(tunVpnInfo, std::string("tunActive"),
                           sysNetEnvInfo.tun_vpn.tun_active, allocator);
  RAPIDJSON_ADDMEMBER_BOOL(tunVpnInfo, std::string("vpnActive"),
                           sysNetEnvInfo.tun_vpn.vpn_active, allocator);
  RAPIDJSON_ADDMEMBER_STRING(tunVpnInfo, std::string("providerName"),
                             sysNetEnvInfo.tun_vpn.provider_name, allocator);
  rapidjson::Value tunVpnInfo_TunIfaces(rapidjson::Type::kArrayType);
  for (const auto &it : sysNetEnvInfo.tun_vpn.tun_ifaces) {
    tunVpnInfo_TunIfaces.PushBack(
        rapidjson::Value().SetString(it.c_str(), allocator).Move(), allocator);
  }
  rapidjson::Value tunVpnInfo_VpnIfaces(rapidjson::Type::kArrayType);
  for (const auto &it : sysNetEnvInfo.tun_vpn.vpn_ifaces) {
    tunVpnInfo_VpnIfaces.PushBack(
        rapidjson::Value().SetString(it.c_str(), allocator).Move(), allocator);
  }
  RAPIDJSON_ADDMEMBER_OBJECT(tunVpnInfo, std::string("tunIfaces"),
                             tunVpnInfo_TunIfaces, allocator);
  RAPIDJSON_ADDMEMBER_OBJECT(tunVpnInfo, std::string("vpnIfaces"),
                             tunVpnInfo_VpnIfaces, allocator);

  RAPIDJSON_ADDMEMBER_OBJECT(doc, std::string("tunVpn"), tunVpnInfo, allocator);

  RAPIDJSON_ADDMEMBER_STRING(doc, std::string("connectionType"),
                             sysNetEnvInfo.connection_type_str, allocator);

  rapidjson::Value localeInfo(rapidjson::Type::kObjectType);
  RAPIDJSON_ADDMEMBER_STRING(localeInfo, std::string("timezoneName"),
                             sysNetEnvInfo.locale.timezone_name, allocator);
  RAPIDJSON_ADDMEMBER_STRING(localeInfo, std::string("timezoneAbbr"),
                             sysNetEnvInfo.locale.timezone_abbr, allocator);
  RAPIDJSON_ADDMEMBER_INT(localeInfo, std::string("utcOffsetSec"),
                          sysNetEnvInfo.locale.utc_offset_sec, allocator);
  RAPIDJSON_ADDMEMBER_STRING(localeInfo, std::string("utcOffsetStr"),
                             sysNetEnvInfo.locale.utc_offset_str, allocator);
  RAPIDJSON_ADDMEMBER_STRING(localeInfo, std::string("language"),
                             sysNetEnvInfo.locale.language, allocator);
  RAPIDJSON_ADDMEMBER_STRING(localeInfo, std::string("locale"),
                             sysNetEnvInfo.locale.locale, allocator);
  RAPIDJSON_ADDMEMBER_STRING(localeInfo, std::string("countryCode"),
                             sysNetEnvInfo.locale.country_code, allocator);

  RAPIDJSON_ADDMEMBER_OBJECT(doc, std::string("localeInfo"), localeInfo,
                             allocator);

  rapidjson::Value tcpStackInfo(rapidjson::Type::kObjectType);
  RAPIDJSON_ADDMEMBER_UINT(tcpStackInfo, std::string("recvWindowSize"),
                           sysNetEnvInfo.tcp_stack.recv_window_size, allocator);
  RAPIDJSON_ADDMEMBER_UINT(tcpStackInfo, std::string("sendBufferSize"),
                           sysNetEnvInfo.tcp_stack.send_buffer_size, allocator);
  RAPIDJSON_ADDMEMBER_UINT(tcpStackInfo, std::string("maxWindowSize"),
                           sysNetEnvInfo.tcp_stack.max_window_size, allocator);
  RAPIDJSON_ADDMEMBER_UINT(tcpStackInfo, std::string("windowScale"),
                           sysNetEnvInfo.tcp_stack.window_scale, allocator);
  RAPIDJSON_ADDMEMBER_UINT(tcpStackInfo, std::string("mss"),
                           sysNetEnvInfo.tcp_stack.mss, allocator);
  RAPIDJSON_ADDMEMBER_UINT(tcpStackInfo, std::string("defaultTTL"),
                           sysNetEnvInfo.tcp_stack.default_ttl, allocator);
  RAPIDJSON_ADDMEMBER_BOOL(tcpStackInfo, std::string("windowScaling"),
                           sysNetEnvInfo.tcp_stack.window_scaling, allocator);
  RAPIDJSON_ADDMEMBER_BOOL(tcpStackInfo, std::string("sackEnabled"),
                           sysNetEnvInfo.tcp_stack.sack_enabled, allocator);
  RAPIDJSON_ADDMEMBER_BOOL(tcpStackInfo, std::string("timestamps"),
                           sysNetEnvInfo.tcp_stack.timestamps, allocator);
  RAPIDJSON_ADDMEMBER_BOOL(tcpStackInfo, std::string("ecnEnabled"),
                           sysNetEnvInfo.tcp_stack.ecn_enabled, allocator);
  RAPIDJSON_ADDMEMBER_UINT(tcpStackInfo, std::string("keepaliveTimeSec"),
                           sysNetEnvInfo.tcp_stack.keepalive_time_sec,
                           allocator);
  RAPIDJSON_ADDMEMBER_UINT(tcpStackInfo, std::string("keepaliveIntvlSec"),
                           sysNetEnvInfo.tcp_stack.keepalive_intvl_sec,
                           allocator);
  RAPIDJSON_ADDMEMBER_UINT(tcpStackInfo, std::string("keepaliveProbes"),
                           sysNetEnvInfo.tcp_stack.keepalive_probes, allocator);
  RAPIDJSON_ADDMEMBER_OBJECT(doc, std::string("tcpStackInfo"), tcpStackInfo,
                             allocator);

  rapidjson::Value tlsFpInfo(rapidjson::Type::kObjectType);
  RAPIDJSON_ADDMEMBER_STRING(tlsFpInfo, std::string("ja3"),
                             sysNetEnvInfo.tls_fp.ja3, allocator);
  RAPIDJSON_ADDMEMBER_STRING(tlsFpInfo, std::string("ja4"),
                             sysNetEnvInfo.tls_fp.ja4, allocator);
  RAPIDJSON_ADDMEMBER_UINT(tlsFpInfo, std::string("tlsVersionMax"),
                           sysNetEnvInfo.tls_fp.tls_version_max, allocator);
  RAPIDJSON_ADDMEMBER_STRING(tlsFpInfo, std::string("tlsVersionStr"),
                             sysNetEnvInfo.tls_fp.tls_version_str, allocator);

  rapidjson::Value cipherSuites(rapidjson::Type::kArrayType);
  for (const auto &it : sysNetEnvInfo.tls_fp.cipher_suites) {
    cipherSuites.PushBack(it, allocator);
  }
  RAPIDJSON_ADDMEMBER_OBJECT(tlsFpInfo, std::string("cipherSuites"),
                             cipherSuites, allocator);

  rapidjson::Value extensions(rapidjson::Type::kArrayType);
  for (const auto &it : sysNetEnvInfo.tls_fp.extensions) {
    extensions.PushBack(it, allocator);
  }
  RAPIDJSON_ADDMEMBER_OBJECT(tlsFpInfo, std::string("extensions"), extensions,
                             allocator);

  rapidjson::Value groups(rapidjson::Type::kArrayType);
  for (const auto &it : sysNetEnvInfo.tls_fp.groups) {
    groups.PushBack(it, allocator);
  }
  RAPIDJSON_ADDMEMBER_OBJECT(tlsFpInfo, std::string("groups"), groups,
                             allocator);

  rapidjson::Value ecPointFmts(rapidjson::Type::kArrayType);
  for (const auto &it : sysNetEnvInfo.tls_fp.ec_point_fmts) {
    ecPointFmts.PushBack(it, allocator);
  }
  RAPIDJSON_ADDMEMBER_OBJECT(tlsFpInfo, std::string("ecPointFmts"), ecPointFmts,
                             allocator);

  rapidjson::Value alpns(rapidjson::Type::kArrayType);
  for (const auto &it : sysNetEnvInfo.tls_fp.alpn) {
    alpns.PushBack(
        rapidjson::Value().SetString(it.c_str(), allocator).Move(), allocator);
  }
  RAPIDJSON_ADDMEMBER_OBJECT(tlsFpInfo, std::string("alpn"), alpns, allocator);

  RAPIDJSON_ADDMEMBER_OBJECT(doc, std::string("tlsFpInfo"), tlsFpInfo,
                             allocator);
  result = Json::toString(doc);
  return result;
}

namespace {
const char *EgressCapabilityName(
    ISystem::EgressProbeInfo::Capability capability) {
  switch (capability) {
  case ISystem::EgressProbeInfo::Capability::GlobalEgress:
    return "GlobalEgress";
  case ISystem::EgressProbeInfo::Capability::DomesticOnly:
    return "DomesticOnly";
  case ISystem::EgressProbeInfo::Capability::Offline:
    return "Offline";
  default:
    return "Unknown";
  }
}
} // namespace

std::string ISystem::DetectSystemEgressToJsonString(uint32_t timeout_ms) {
  auto probe = DetectSystemEgress(timeout_ms);
  probe.capability_str = EgressCapabilityName(probe.capability);

  rapidjson::Document doc(rapidjson::Type::kObjectType);
  auto &allocator = doc.GetAllocator();

  RAPIDJSON_ADDMEMBER_STRING(doc, std::string("capability"),
                             probe.capability_str, allocator);
  RAPIDJSON_ADDMEMBER_UINT(doc, std::string("timeoutMs"), probe.timeout_ms,
                           allocator);
  RAPIDJSON_ADDMEMBER_STRING(doc, std::string("globalUrl"), probe.global_url,
                             allocator);
  RAPIDJSON_ADDMEMBER_STRING(doc, std::string("domesticUrl"),
                             probe.domestic_url, allocator);

  rapidjson::Value global(rapidjson::Type::kObjectType);
  RAPIDJSON_ADDMEMBER_BOOL(global, std::string("checked"), probe.global_checked,
                           allocator);
  RAPIDJSON_ADDMEMBER_BOOL(global, std::string("ok"), probe.global_ok,
                           allocator);
  RAPIDJSON_ADDMEMBER_INT(global, std::string("status"), probe.global_status,
                          allocator);
  RAPIDJSON_ADDMEMBER_STRING(global, std::string("error"), probe.global_error,
                             allocator);
  RAPIDJSON_ADDMEMBER_OBJECT(doc, std::string("globalProbe"), global,
                             allocator);

  rapidjson::Value domestic(rapidjson::Type::kObjectType);
  RAPIDJSON_ADDMEMBER_BOOL(domestic, std::string("checked"),
                           probe.domestic_checked, allocator);
  RAPIDJSON_ADDMEMBER_BOOL(domestic, std::string("ok"), probe.domestic_ok,
                           allocator);
  RAPIDJSON_ADDMEMBER_INT(domestic, std::string("status"),
                          probe.domestic_status, allocator);
  RAPIDJSON_ADDMEMBER_STRING(domestic, std::string("error"),
                             probe.domestic_error, allocator);
  RAPIDJSON_ADDMEMBER_OBJECT(doc, std::string("domesticProbe"), domestic,
                             allocator);

  rapidjson::Value proxy(rapidjson::Type::kObjectType);
  RAPIDJSON_ADDMEMBER_BOOL(proxy, std::string("present"),
                           probe.system_proxy_present, allocator);
  RAPIDJSON_ADDMEMBER_STRING(proxy, std::string("type"),
                             probe.system_proxy_type, allocator);
  RAPIDJSON_ADDMEMBER_STRING(proxy, std::string("host"),
                             probe.system_proxy_host, allocator);
  RAPIDJSON_ADDMEMBER_UINT(proxy, std::string("port"),
                           probe.system_proxy_port, allocator);
  RAPIDJSON_ADDMEMBER_BOOL(proxy, std::string("autoDetect"),
                           probe.proxy_auto_detect, allocator);
  RAPIDJSON_ADDMEMBER_STRING(proxy, std::string("pacUrl"),
                             probe.proxy_pac_url, allocator);
  RAPIDJSON_ADDMEMBER_OBJECT(doc, std::string("systemProxy"), proxy,
                             allocator);

  RAPIDJSON_ADDMEMBER_BOOL(doc, std::string("tunActive"), probe.tun_active,
                           allocator);
  RAPIDJSON_ADDMEMBER_BOOL(doc, std::string("vpnActive"), probe.vpn_active,
                           allocator);
  RAPIDJSON_ADDMEMBER_STRING(doc, std::string("connectionType"),
                             probe.connection_type, allocator);

  return Json::toString(doc);
}
