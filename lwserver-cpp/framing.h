// Length-prefixed message framing shared with the Python clients.

#ifndef LWSERVER_CPP_FRAMING_H_
#define LWSERVER_CPP_FRAMING_H_

#include <string>
#include <string_view>
#include <vector>

namespace lwserver {

// Prefixes the payload with its size as a 4-byte big-endian integer.
std::string Frame(std::string_view payload);

// Splits a byte stream into complete length-prefixed payloads.
class FrameDecoder {
 public:
  std::vector<std::string> Feed(std::string_view data);

 private:
  std::string buffer_;
};

}  // namespace lwserver

#endif  // LWSERVER_CPP_FRAMING_H_
