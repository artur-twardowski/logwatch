// Console logging with the same levels and colors as the Python lwserver.

#ifndef LWSERVER_CPP_LOG_H_
#define LWSERVER_CPP_LOG_H_

#include <cstdlib>
#include <format>
#include <string>
#include <utility>

namespace lwserver {

// A message is printed when the configured verbosity is at least its
// severity value.
enum class Severity : int {
  kError = 1,
  kWarning = 2,
  kInfo = 3,
  kDebug = 4,
};

void SetLogLevel(int level);
void IncreaseLogLevel(int amount);
void EmitLog(Severity severity, const std::string& message);

template <typename... Args>
void LogDebug(std::format_string<Args...> fmt, Args&&... args) {
  EmitLog(Severity::kDebug, std::format(fmt, std::forward<Args>(args)...));
}

template <typename... Args>
void LogInfo(std::format_string<Args...> fmt, Args&&... args) {
  EmitLog(Severity::kInfo, std::format(fmt, std::forward<Args>(args)...));
}

template <typename... Args>
void LogWarning(std::format_string<Args...> fmt, Args&&... args) {
  EmitLog(Severity::kWarning, std::format(fmt, std::forward<Args>(args)...));
}

template <typename... Args>
void LogError(std::format_string<Args...> fmt, Args&&... args) {
  EmitLog(Severity::kError, std::format(fmt, std::forward<Args>(args)...));
}

// Logs an error and terminates the process with exit code 1.
template <typename... Args>
[[noreturn]] void FatalError(std::format_string<Args...> fmt, Args&&... args) {
  EmitLog(Severity::kError, std::format(fmt, std::forward<Args>(args)...));
  std::exit(1);
}

}  // namespace lwserver

#endif  // LWSERVER_CPP_LOG_H_
