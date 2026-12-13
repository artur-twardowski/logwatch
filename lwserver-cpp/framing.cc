#include "framing.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace lwserver {
namespace {

constexpr size_t kHeaderSize = 4;

uint8_t ByteAt(const std::string& buffer, size_t index) {
  return static_cast<uint8_t>(buffer[index]);
}

}  // namespace

std::string Frame(std::string_view payload) {
  const auto length = static_cast<uint32_t>(payload.size());
  std::string result;
  result.reserve(kHeaderSize + payload.size());
  result.push_back(static_cast<char>((length >> 24) & 0xFF));
  result.push_back(static_cast<char>((length >> 16) & 0xFF));
  result.push_back(static_cast<char>((length >> 8) & 0xFF));
  result.push_back(static_cast<char>(length & 0xFF));
  result.append(payload);
  return result;
}

std::vector<std::string> FrameDecoder::Feed(std::string_view data) {
  buffer_.append(data);

  std::vector<std::string> payloads;
  size_t offset = 0;
  while (buffer_.size() - offset >= kHeaderSize) {
    const size_t base = offset;
    const uint32_t length =
        (static_cast<uint32_t>(ByteAt(buffer_, base)) << 24) |
        (static_cast<uint32_t>(ByteAt(buffer_, base + 1)) << 16) |
        (static_cast<uint32_t>(ByteAt(buffer_, base + 2)) << 8) |
        static_cast<uint32_t>(ByteAt(buffer_, base + 3));
    if (buffer_.size() - offset - kHeaderSize < length) {
      break;
    }
    payloads.push_back(buffer_.substr(offset + kHeaderSize, length));
    offset += kHeaderSize + length;
  }
  buffer_.erase(0, offset);
  return payloads;
}

}  // namespace lwserver
