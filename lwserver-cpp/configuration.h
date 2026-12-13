// Server configuration read from YAML files and command-line options.

#ifndef LWSERVER_CPP_CONFIGURATION_H_
#define LWSERVER_CPP_CONFIGURATION_H_

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lwserver {

struct SeparationRule {
  std::string method = "by-newline";
  bool trim = false;
};

struct ActionDefinition {
  enum class Type { kSubprocess, kSsh };

  Type type = Type::kSubprocess;
  // The local command for subprocesses, or the remote command for SSH.
  std::string command;
  // SSH sessions only.
  std::string host;
  std::string user;
  std::optional<int> port;
  std::map<std::string, std::string> ssh_options;
  // Actions that must finish without error before this one starts.
  std::vector<std::string> awaited_actions;

  std::string CommandLine() const;
};

class Configuration {
 public:
  // Terminates the process on a missing or malformed file.
  void ReadFile(const std::string& path);
  void AddSubprocessEndpoint(const std::string& register_name,
                             const std::string& command);

  // Maps an endpoint register to the name of its action.
  std::map<std::string, std::string> endpoint_registers;
  // Contains endpoints and actions, keyed by name.
  std::map<std::string, ActionDefinition> actions;
  std::map<std::string, SeparationRule> event_separation_rules;

  std::optional<std::string> socket_addr;
  std::optional<int> socket_port;
  std::optional<std::string> socket_file;
  std::optional<int64_t> late_join_buf_size;
  // Parsed for compatibility with the Python server; not used by lwserver.
  bool stay_active = false;
};

}  // namespace lwserver

#endif  // LWSERVER_CPP_CONFIGURATION_H_
