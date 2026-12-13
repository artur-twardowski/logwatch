#include "configuration.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <string>

#include "log.h"
#include "text.h"

namespace lwserver {
namespace {

std::string NormalizeCommand(const std::string& command) {
  std::string result(TrimWhitespace(command));
  std::replace(result.begin(), result.end(), '\n', ';');
  return result;
}

template <typename T>
std::optional<T> OptionalValue(const YAML::Node& node, const char* key) {
  if (!node[key] || node[key].IsNull()) {
    return std::nullopt;
  }
  return node[key].as<T>();
}

SeparationRule ParseSeparationRule(const YAML::Node& node) {
  SeparationRule rule;
  if (!node.IsDefined()) {
    return rule;
  }
  if (!node["method"]) {
    FatalError(
        "\"method\" field must be specified for event separation "
        "specification");
  }
  rule.method = node["method"].as<std::string>();
  if (node["trim"]) {
    rule.trim = node["trim"].as<bool>();
  }
  return rule;
}

ActionDefinition ParseAction(const YAML::Node& node, const std::string& name) {
  ActionDefinition definition;
  for (const auto& item : node["await"]) {
    if (item["completed"]) {
      definition.awaited_actions.push_back(item["completed"].as<std::string>());
    }
  }

  const std::string type = node["type"].as<std::string>();
  if (type == "subprocess") {
    if (!node["command"]) {
      FatalError("Subprocess endpoint must have a command specified");
    }
    definition.type = ActionDefinition::Type::kSubprocess;
    definition.command = NormalizeCommand(node["command"].as<std::string>());
  } else if (type == "ssh") {
    if (!node["address"]) {
      FatalError("SSH endpoint must have the host address specified");
    }
    if (!node["user"]) {
      FatalError("SSH endpoint must have the user name specified");
    }
    if (!node["command"]) {
      FatalError("SSH endpoint must have the command specified");
    }
    definition.type = ActionDefinition::Type::kSsh;
    definition.host = node["address"].as<std::string>();
    definition.user = node["user"].as<std::string>();
    definition.command = NormalizeCommand(node["command"].as<std::string>());
    if (node["port"]) {
      definition.port = node["port"].as<int>();
    }
    if (node["options"]) {
      for (const auto& option : node["options"]) {
        definition.ssh_options[option.first.as<std::string>()] =
            option.second.as<std::string>();
      }
    }
  } else {
    FatalError("Unknown type \"{}\" of action \"{}\"", type, name);
  }
  return definition;
}

}  // namespace

std::string ActionDefinition::CommandLine() const {
  if (type == Type::kSubprocess) {
    return command;
  }
  std::string line = std::format("ssh {}@{}", user, host);
  if (port) {
    line += std::format(" -p {}", *port);
  }
  for (const auto& [key, value] : ssh_options) {
    line += std::format(" -o {}={}", key, value);
  }
  line += std::format(" '{}'", command);
  return line;
}

void Configuration::AddSubprocessEndpoint(const std::string& register_name,
                                          const std::string& command) {
  const std::string name = "&" + register_name;
  ActionDefinition definition;
  definition.command = NormalizeCommand(command);
  actions[name] = definition;
  endpoint_registers[register_name] = name;
  event_separation_rules[name] = SeparationRule();
}

void Configuration::ReadFile(const std::string& path) {
  try {
    const YAML::Node root = YAML::LoadFile(path);
    if (!root["server"]) {
      FatalError("Configuration file does not have \"server\" section");
    }

    const YAML::Node server = root["server"];
    socket_addr = OptionalValue<std::string>(server, "socket-addr");
    socket_port = OptionalValue<int>(server, "socket-port");
    socket_file = OptionalValue<std::string>(server, "socket-file");
    late_join_buf_size =
        OptionalValue<int64_t>(server, "late-joiners-buffer-size");
    if (server["stay-active"]) {
      stay_active = server["stay-active"].as<bool>();
    }

    for (const auto& endpoint : server["endpoints"]) {
      if (!endpoint["type"]) {
        FatalError("Endpoint type must be provided");
      }
      if (!endpoint["register"]) {
        FatalError("Endpoint register must be provided");
      }
      const std::string register_name = endpoint["register"].as<std::string>();
      const std::string name = endpoint["name"]
                                   ? endpoint["name"].as<std::string>()
                                   : "&" + register_name;

      actions[name] = ParseAction(endpoint, name);
      endpoint_registers[register_name] = name;
      event_separation_rules[name] =
          ParseSeparationRule(endpoint["event-separation"]);
    }

    for (const auto& action : server["actions"]) {
      if (!action["type"]) {
        FatalError("Action type must be provided");
      }
      if (!action["name"]) {
        FatalError("Action name must be provided");
      }
      const std::string name = action["name"].as<std::string>();

      actions[name] = ParseAction(action, name);
      event_separation_rules[name] =
          ParseSeparationRule(action["event-separation"]);
    }
  } catch (const YAML::Exception& error) {
    FatalError("Cannot read configuration file {}: {}", path, error.what());
  }
}

}  // namespace lwserver
