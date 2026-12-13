#ifndef LWSERVER_CPP_TEXT_H_
#define LWSERVER_CPP_TEXT_H_

#include <cstddef>
#include <string_view>

namespace lwserver {

// Removes leading and trailing whitespace, like Python's str.strip().
inline std::string_view TrimWhitespace(std::string_view text) {
  constexpr std::string_view kWhitespace = " \t\n\r\f\v";
  const size_t first = text.find_first_not_of(kWhitespace);
  if (first == std::string_view::npos) {
    return {};
  }
  const size_t last = text.find_last_not_of(kWhitespace);
  return text.substr(first, last - first + 1);
}

}  // namespace lwserver

#endif  // LWSERVER_CPP_TEXT_H_
