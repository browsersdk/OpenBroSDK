#include <libstl.hpp>

using namespace stl;

namespace {
constexpr uint32_t kRouteDataFlagHead = 0xFEFF;
constexpr uint32_t kRouteDataFlagTail = 0x200B;
constexpr size_t kPortableWordBytes = sizeof(uint32_t);
constexpr size_t kLegacyMacWordBytes = sizeof(uint64_t);
constexpr size_t kPortableRouteBytes = 3 * kPortableWordBytes;

void AppendUint32LE(std::string &out, uint32_t value) {
  for (size_t i = 0; i < sizeof(value); ++i)
    out.push_back(static_cast<char>((value >> (i * 8)) & 0xFF));
}

bool ReadWordLE(const std::string &in, size_t offset, size_t word_bytes,
                uint64_t &value) {
  if ((word_bytes != kPortableWordBytes &&
       word_bytes != kLegacyMacWordBytes) ||
      offset > in.size() || in.size() - offset < word_bytes)
    return false;
  value = 0;
  for (size_t i = 0; i < word_bytes; ++i) {
    value |= static_cast<uint64_t>(
                 static_cast<unsigned char>(in[offset + i]))
             << (i * 8);
  }
  return true;
}

bool DecodePacket(const std::string &in, size_t word_bytes,
                  Packet::Map &out) {
  const size_t header_bytes = 4 * word_bytes;
  const size_t route_bytes = 3 * word_bytes;
  if (in.size() < header_bytes)
    return false;

  uint64_t flag_head = 0;
  uint64_t count = 0;
  uint64_t declared_payload_bytes = 0;
  uint64_t flag_tail = 0;
  if (!ReadWordLE(in, 0, word_bytes, flag_head) ||
      !ReadWordLE(in, word_bytes, word_bytes, count) ||
      !ReadWordLE(in, 2 * word_bytes, word_bytes, declared_payload_bytes) ||
      !ReadWordLE(in, 3 * word_bytes, word_bytes, flag_tail) ||
      flag_head != kRouteDataFlagHead || flag_tail != kRouteDataFlagTail ||
      count == 0 || count > (in.size() - header_bytes) / route_bytes)
    return false;

  size_t info_pos = header_bytes;
  uint64_t payload_bytes = 0;
  Packet::Map decoded;
  for (uint64_t index = 0; index < count; ++index) {
    uint64_t identifier = 0;
    uint64_t position = 0;
    uint64_t value_size = 0;
    if (!ReadWordLE(in, info_pos, word_bytes, identifier) ||
        !ReadWordLE(in, info_pos + word_bytes, word_bytes, position) ||
        !ReadWordLE(in, info_pos + 2 * word_bytes, word_bytes, value_size) ||
        identifier > (std::numeric_limits<Packet::Key>::max)() ||
        position != info_pos || value_size > in.size() - info_pos - route_bytes)
      return false;

    info_pos += route_bytes;
    if (payload_bytes > (std::numeric_limits<uint64_t>::max)() - value_size ||
        !decoded
             .emplace(static_cast<Packet::Key>(identifier),
                      std::string(in.data() + info_pos,
                                  static_cast<size_t>(value_size)))
             .second)
      return false;
    payload_bytes += value_size;
    info_pos += static_cast<size_t>(value_size);
  }

  if (info_pos != in.size() || payload_bytes != declared_payload_bytes ||
      decoded.size() != static_cast<size_t>(count))
    return false;
  out = std::move(decoded);
  return true;
}
} // namespace

bool Packet::Made(const Packet::Map &in, std::string &out) const {
  out.clear();
  if (in.empty() || in.size() > (std::numeric_limits<uint32_t>::max)())
    return false;

  AppendUint32LE(out, kRouteDataFlagHead);
  AppendUint32LE(out, static_cast<uint32_t>(in.size()));
  AppendUint32LE(out, 0);
  AppendUint32LE(out, kRouteDataFlagTail);

  uint32_t payload_bytes = 0;
  for (const auto &node : in) {
    constexpr size_t max_portable_size =
        (std::numeric_limits<uint32_t>::max)();
    if (node.second.size() > (std::numeric_limits<uint32_t>::max)() ||
        out.size() > max_portable_size - kPortableRouteBytes ||
        node.second.size() >
            max_portable_size - out.size() - kPortableRouteBytes ||
        node.second.size() >
            (std::numeric_limits<uint32_t>::max)() - payload_bytes) {
      out.clear();
      return false;
    }

    AppendUint32LE(out, node.first);
    AppendUint32LE(out, static_cast<uint32_t>(out.size() - sizeof(uint32_t)));
    AppendUint32LE(out, static_cast<uint32_t>(node.second.size()));
    out.append(node.second);
    payload_bytes += static_cast<uint32_t>(node.second.size());
  }

  for (size_t i = 0; i < sizeof(payload_bytes); ++i)
    out[2 * sizeof(uint32_t) + i] =
        static_cast<char>((payload_bytes >> (i * 8)) & 0xFF);
  return true;
}

bool Packet::UnMade(const std::string &in, Packet::Map &out) const {
  out.clear();
  if (DecodePacket(in, kPortableWordBytes, out))
    return true;
  out.clear();
  return DecodePacket(in, kLegacyMacWordBytes, out);
}
