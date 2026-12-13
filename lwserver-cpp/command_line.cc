#include "command_line.h"

#include <cctype>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#include "log.h"

namespace lwserver {
namespace {

// Makes sure the option has as many operands as it names.
void RequireOperands(const std::vector<std::string>& args, size_t index,
                     std::initializer_list<const char*> names) {
  const std::string option = args[index];
  if (index + names.size() >= args.size()) {
    if (names.size() == 1) {
      FatalError("Option {} requires {} argument", option, *names.begin());
    }
    std::string list;
    for (const char* name : names) {
      if (!list.empty()) {
        list += ", ";
      }
      list += name;
    }
    FatalError("Option {} requires {} arguments: {}", option, names.size(),
               list);
  }
}

bool ParseYesNo(const std::string& option, const std::string& value) {
  std::string lowered = value;
  for (char& c : lowered) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  if (lowered == "no") {
    return false;
  }
  if (lowered == "yes") {
    return true;
  }
  FatalError(
      "Incorrect argument for {} (\"{}\"); valid values are \"yes\" or "
      "\"no\" (case-insensitive)",
      option, value);
}

int ParsePort(const std::string& value) {
  int port = 0;
  const char* end = value.data() + value.size();
  const auto result = std::from_chars(value.data(), end, port);
  if (result.ec != std::errc() || result.ptr != end) {
    FatalError("Invalid port number \"{}\"", value);
  }
  return port;
}

void PrintUsage() {
  std::printf("USAGE: lwserver <config-file> [options]\n");
  std::printf("Available options:\n");
  std::printf("\n * -p | --process <endpoint-name> <command>\n");
  std::printf("   Add a subprocess endpoint executing the specified command\n");
  std::printf("\n * -P | --port <port>\n");
  std::printf("   Override the port number at which the server will listen\n");
  std::printf("\n * -F | --socket-file <path>\n");
  std::printf("   Listen on a UNIX socket file at the specified path\n");
  std::printf("\n * -a | --stay-active <yes|no>\n");
  std::printf("   Override the stay-active option from the configuration\n");
  std::printf("\n * -v[v...] | --verbose\n");
  std::printf("   Increase the level of verbosity of console logs\n");
}

}  // namespace

Configuration ParseCommandLine(const std::vector<std::string>& args) {
  Configuration config;
  // Command-line values override the configuration files, whatever their
  // position on the command line.
  std::optional<int> port_override;
  std::optional<std::string> socket_file_override;
  std::optional<bool> stay_active_override;

  for (size_t i = 0; i < args.size(); ++i) {
    const std::string& arg = args[i];
    if (arg == "-p" || arg == "--process") {
      RequireOperands(args, i, {"endpoint-register", "command"});
      config.AddSubprocessEndpoint(args[i + 1], args[i + 2]);
      i += 2;
    } else if (arg == "-P" || arg == "--port") {
      RequireOperands(args, i, {"port"});
      port_override = ParsePort(args[i + 1]);
      i += 1;
    } else if (arg == "-F" || arg == "--socket-file") {
      RequireOperands(args, i, {"path"});
      socket_file_override = args[i + 1];
      i += 1;
    } else if (arg == "-a" || arg == "--stay-active") {
      RequireOperands(args, i, {"yes/no"});
      stay_active_override = ParseYesNo(arg, args[i + 1]);
      i += 1;
    } else if (arg == "--verbose") {
      IncreaseLogLevel(1);
    } else if (arg.starts_with("-v")) {
      IncreaseLogLevel(static_cast<int>(arg.size() - 1));
    } else if (arg == "--help") {
      PrintUsage();
      std::exit(0);
    } else if (!arg.starts_with('-')) {
      config.ReadFile(arg);
    } else {
      FatalError("Unknown option: {}", arg);
    }
  }

  if (port_override) {
    config.socket_port = port_override;
  }
  if (socket_file_override) {
    config.socket_file = socket_file_override;
  }
  if (stay_active_override) {
    config.stay_active = *stay_active_override;
  }
  return config;
}

}  // namespace lwserver
