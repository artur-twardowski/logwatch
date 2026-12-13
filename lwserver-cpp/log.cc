#include "log.h"

#include <atomic>
#include <cstdio>
#include <mutex>
#include <string>

namespace lwserver {
namespace {

// Errors only, until the command line raises the verbosity.
std::atomic<int> g_log_level{1};
std::mutex g_output_mutex;

}  // namespace

void SetLogLevel(int level) { g_log_level = level; }

void IncreaseLogLevel(int amount) { g_log_level += amount; }

void EmitLog(Severity severity, const std::string& message) {
  if (g_log_level.load() < static_cast<int>(severity)) {
    return;
  }

  std::string line;
  switch (severity) {
    case Severity::kDebug:
      line = "\x1b[35mDEBUG: " + message + "\x1b[0m";
      break;
    case Severity::kInfo:
      line = "\x1b[1;37m" + message + "\x1b[0m";
      break;
    case Severity::kWarning:
      line = "\x1b[1;33mWARNING: " + message + "\x1b[0m";
      break;
    case Severity::kError:
      line = "\x1b[1;31mERROR: " + message + "\x1b[0m";
      break;
  }

  std::lock_guard lock(g_output_mutex);
  std::fputs(line.c_str(), stdout);
  std::fputc('\n', stdout);
  std::fflush(stdout);
}

}  // namespace lwserver
