// Starts actions when their preconditions are met and tracks their states.

#ifndef LWSERVER_CPP_ACTION_MANAGER_H_
#define LWSERVER_CPP_ACTION_MANAGER_H_

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "configuration.h"
#include "separators.h"
#include "service_manager.h"
#include "subprocess.h"

namespace lwserver {

enum class ActionState : int {
  kAwaiting = 0,
  kRunning = 1,
  kFinished = 2,
  kFinishedWithError = 3,
  kTerminating = 4,
};

class ActionManager {
 public:
  // The manager does not own the services.
  explicit ActionManager(ServiceManager* services);

  ActionManager(const ActionManager&) = delete;
  ActionManager& operator=(const ActionManager&) = delete;

  void SetSeparationRule(const std::string& action, const SeparationRule& rule);
  void Register(const std::string& name, const ActionDefinition& definition);
  // Terminates the process if an action awaits an unknown action.
  void ValidatePreconditions() const;
  void BindEndpoint(const std::string& action,
                    const std::string& register_name);
  void SendToEndpoint(const std::string& register_name,
                      const std::string& data);

  // Starts every action whose preconditions are met and publishes the states.
  // Returns true while some action has not finished yet.
  bool Execute(bool print_debug_line);
  std::map<std::string, ActionStatus> GetActionStates();
  void Stop();

 private:
  struct Entry {
    std::unique_ptr<Subprocess> process;
    std::vector<std::string> awaited_actions;
    ActionState state = ActionState::kAwaiting;
  };

  void OnData(const std::string& action, const std::string& fd,
              std::string_view data);
  void NotifyFinished(const std::string& action, int exit_code);
  bool CanBeRun(const std::string& action) const;
  std::string ResolveRegister(const std::string& action) const;

  ServiceManager* services_;
  std::mutex mutex_;
  std::map<std::string, Entry> actions_;
  std::map<std::string, std::unique_ptr<Separator>> separators_;
  std::map<std::string, std::string> register_by_action_;
  std::map<std::string, std::string> action_by_register_;
  std::map<std::string, ActionStatus> published_;
};

}  // namespace lwserver

#endif  // LWSERVER_CPP_ACTION_MANAGER_H_
