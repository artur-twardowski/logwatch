#include "separators.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "log.h"
#include "text.h"

namespace lwserver {

Separator::Separator(EventCallback on_event) : on_event_(std::move(on_event)) {}

void Separator::Feed(const std::string& fd, std::string_view data) {
  std::lock_guard lock(mutex_);
  FeedLocked(fd, data);
}

void Separator::Emit(const std::string& fd, std::string_view event) {
  on_event_(fd, event);
}

ByNewlineSeparator::ByNewlineSeparator(bool trim, EventCallback on_event)
    : Separator(std::move(on_event)), trim_(trim) {}

void ByNewlineSeparator::FeedLocked(const std::string& fd,
                                    std::string_view data) {
  std::string& buffer = buffers_[fd];
  buffer.append(data);

  size_t line_start = 0;
  size_t newline;
  while ((newline = buffer.find('\n', line_start)) != std::string::npos) {
    std::string_view line(buffer.data() + line_start, newline - line_start);
    Emit(fd, trim_ ? TrimWhitespace(line) : line);
    line_start = newline + 1;
  }
  buffer.erase(0, line_start);
}

ByBracketsSeparator::ByBracketsSeparator(bool trim, EventCallback on_event)
    : Separator(std::move(on_event)), trim_(trim) {}

void ByBracketsSeparator::Analyzer::Push(std::string_view data,
                                         std::vector<std::string>* events) {
  size_t remainder_start = 0;
  bool quoting = false;
  for (size_t pos = 0; pos < data.size(); ++pos) {
    const char c = data[pos];
    if (c == '{' && !quoting) {
      ++nest_level_;
    } else if (c == '}' && !quoting) {
      --nest_level_;
      if (nest_level_ <= 0) {
        nest_level_ = 0;
        events->push_back(data_ +
                          std::string(data.substr(remainder_start,
                                                  pos + 1 - remainder_start)));
        data_.clear();
        remainder_start = pos + 1;
      }
    } else if (c == '"') {
      quoting = !quoting;
    }
  }
  data_.append(data.substr(remainder_start));
}

void ByBracketsSeparator::FeedLocked(const std::string& fd,
                                     std::string_view data) {
  std::vector<std::string> events;
  analyzers_[fd].Push(data, &events);
  for (const std::string& event : events) {
    Emit(fd, trim_ ? TrimWhitespace(event) : std::string_view(event));
  }
}

std::unique_ptr<Separator> CreateSeparator(const std::string& method, bool trim,
                                           Separator::EventCallback on_event) {
  if (method == "by-newline") {
    return std::make_unique<ByNewlineSeparator>(trim, std::move(on_event));
  }
  if (method == "by-brackets") {
    return std::make_unique<ByBracketsSeparator>(trim, std::move(on_event));
  }
  FatalError("Invalid event separation method: {}", method);
}

}  // namespace lwserver
