#include "action_manager.h"

#include <format>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>

#include "log.h"

namespace lwserver {
namespace {

std::string StateName(ActionState state) {
  switch (state) {
    case ActionState::kAwaiting:
      return "awaiting";
    case ActionState::kRunning:
      return "running";
    case ActionState::kFinished:
      return "finished";
    case ActionState::kFinishedWithError:
      return "finished-error";
    case ActionState::kTerminating:
      return "terminating";
  }
  return "unknown";
}

bool IsFinished(ActionState state) {
  return state == ActionState::kFinished ||
         state == ActionState::kFinishedWithError;
}

}  // namespace

ActionManager::ActionManager(ServiceManager* services) : services_(services) {}

void ActionManager::SetSeparationRule(const std::string& action,
                                      const SeparationRule& rule) {
  separators_[action] = CreateSeparator(
      rule.method, rule.trim,
      [this, action](const std::string& fd, std::string_view data) {
        services_->BroadcastData(ResolveRegister(action), action, fd, data);
      });
}

void ActionManager::Register(const std::string& name,
                             const ActionDefinition& definition) {
  if (actions_.contains(name)) {
    FatalError("Action name \"{}\" used multiple times", name);
  }

  Entry entry;
  entry.awaited_actions = definition.awaited_actions;
  entry.process = std::make_unique<Subprocess>(
      definition.CommandLine(), name,
      [this, name](const std::string& fd, std::string_view data) {
        OnData(name, fd, data);
      });
  LogInfo("Registered action {}: {}", name, definition.CommandLine());
  actions_.emplace(name, std::move(entry));

  if (!separators_.contains(name)) {
    LogWarning("No separator defined for {}, falling back to by-newline", name);
    SetSeparationRule(name, SeparationRule{"by-newline", true});
  }
}

void ActionManager::ValidatePreconditions() const {
  for (const auto& [name, entry] : actions_) {
    for (const std::string& awaited : entry.awaited_actions) {
      if (!actions_.contains(awaited)) {
        FatalError("Action \"{}\" awaits unknown action \"{}\"", name, awaited);
      }
    }
  }
}

void ActionManager::BindEndpoint(const std::string& action,
                                 const std::string& register_name) {
  if (!actions_.contains(action)) {
    FatalError("Endpoint register \"{}\" refers to unknown action \"{}\"",
               register_name, action);
  }
  register_by_action_[action] = register_name;
  action_by_register_[register_name] = action;
}

void ActionManager::SendToEndpoint(const std::string& register_name,
                                   const std::string& data) {
  auto it = action_by_register_.find(register_name);
  if (it != action_by_register_.end()) {
    actions_.at(it->second).process->Send(data);
  }
}

bool ActionManager::Execute(bool print_debug_line) {
  std::lock_guard lock(mutex_);

  for (auto& [name, entry] : actions_) {
    if (!CanBeRun(name)) {
      continue;
    }
    entry.process->SetCommandFinishedCallback(
        [this, name](int exit_code) { NotifyFinished(name, exit_code); });
    entry.state = ActionState::kRunning;
    entry.process->Run();
  }

  int finished = 0;
  std::string debug_line = "Actions summary:";
  for (const auto& [name, entry] : actions_) {
    published_[name] =
        ActionStatus{ResolveRegister(name), static_cast<int>(entry.state)};
    debug_line += std::format(" {}:{}", name, StateName(entry.state));
    if (IsFinished(entry.state)) {
      ++finished;
    }
  }
  const int total = static_cast<int>(actions_.size());
  debug_line += std::format(" finished_actions={}/{}", finished, total);
  if (print_debug_line) {
    LogDebug("{}", debug_line);
  }
  return finished < total;
}

std::map<std::string, ActionStatus> ActionManager::GetActionStates() {
  std::lock_guard lock(mutex_);
  return published_;
}

void ActionManager::Stop() {
  std::lock_guard lock(mutex_);
  for (auto& [name, entry] : actions_) {
    if (entry.state == ActionState::kAwaiting) {
      LogInfo("Action {} has not been started yet, marking as finished", name);
      entry.state = ActionState::kFinished;
    } else if (entry.state == ActionState::kRunning) {
      LogInfo("Terminating action {}", name);
      entry.process->Stop();
      entry.state = ActionState::kTerminating;
    }
  }
}

void ActionManager::OnData(const std::string& action, const std::string& fd,
                           std::string_view data) {
  separators_.at(action)->Feed(fd, data);
}

void ActionManager::NotifyFinished(const std::string& action, int exit_code) {
  std::lock_guard lock(mutex_);
  actions_.at(action).state =
      exit_code == 0 ? ActionState::kFinished : ActionState::kFinishedWithError;
}

// Requires mutex_ to be held.
bool ActionManager::CanBeRun(const std::string& action) const {
  const Entry& entry = actions_.at(action);
  if (entry.state != ActionState::kAwaiting) {
    return false;
  }
  for (const std::string& awaited : entry.awaited_actions) {
    if (actions_.at(awaited).state != ActionState::kFinished) {
      return false;
    }
  }
  return true;
}

std::string ActionManager::ResolveRegister(const std::string& action) const {
  auto it = register_by_action_.find(action);
  return it == register_by_action_.end() ? "-" : it->second;
}

}  // namespace lwserver
