// lwserver: collects output of configured endpoints and actions and
// distributes it to connected logwatch clients.

#include <signal.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "action_manager.h"
#include "command_line.h"
#include "configuration.h"
#include "log.h"
#include "logwatch.pb.h"
#include "service_manager.h"
#include "tcp_server.h"

namespace lwserver {
namespace {

constexpr char kVersion[] = "0.3";
constexpr auto kTickInterval = std::chrono::milliseconds(100);
constexpr int64_t kTicksPerKeepalive = 4;
constexpr int64_t kTicksPerSeqStep = 10;

std::atomic<bool> g_termination_requested{false};

void OnTerminationSignal(int) { g_termination_requested = true; }

void InstallSignalHandlers() {
  struct sigaction action {};
  action.sa_handler = OnTerminationSignal;
  sigemptyset(&action.sa_mask);
  sigaction(SIGINT, &action, nullptr);
  sigaction(SIGTERM, &action, nullptr);
  // A client disconnecting must not terminate the server.
  signal(SIGPIPE, SIG_IGN);
}

void HandleClientMessage(TcpServer& server, uint64_t client_id,
                         std::string_view payload, ServiceManager& services,
                         ActionManager& actions) {
  logwatch::ClientMessage message;
  if (!message.ParseFromArray(payload.data(),
                              static_cast<int>(payload.size()))) {
    LogError("Failed to parse message");
    return;
  }

  switch (message.message_case()) {
    case logwatch::ClientMessage::kSetMarker:
      services.BroadcastMarker(message.set_marker().name());
      break;
    case logwatch::ClientMessage::kGetLateJoinRecords:
      services.SendLateJoinRecords(server, client_id);
      break;
    case logwatch::ClientMessage::kSendStdin:
      actions.SendToEndpoint(message.send_stdin().endpoint_register(),
                             message.send_stdin().data() + "\n");
      break;
    case logwatch::ClientMessage::kStopAll:
      actions.Stop();
      break;
    case logwatch::ClientMessage::MESSAGE_NOT_SET:
      break;
  }
}

int Run(int argc, char** argv) {
  std::printf("*** LOGWATCH v%s: lwserver\n", kVersion);
  const std::vector<std::string> args(argv + 1, argv + argc);
  const Configuration config = ParseCommandLine(args);

  ServiceManager services;
  services.SetLateJoinBufferSize(config.late_join_buf_size);

  ActionManager actions(&services);
  for (const auto& [name, rule] : config.event_separation_rules) {
    actions.SetSeparationRule(name, rule);
  }
  for (const auto& [name, definition] : config.actions) {
    actions.Register(name, definition);
  }
  actions.ValidatePreconditions();
  for (const auto& [register_name, name] : config.endpoint_registers) {
    actions.BindEndpoint(name, register_name);
  }

  std::vector<std::unique_ptr<TcpServer>> servers;
  if (config.socket_port) {
    servers.push_back(std::make_unique<TcpServer>(
        config.socket_addr.value_or(""), *config.socket_port));
  }
  if (config.socket_file) {
    servers.push_back(std::make_unique<TcpServer>(*config.socket_file));
  }
  for (const auto& server : servers) {
    TcpServer* raw = server.get();
    raw->SetMessageHandler([raw, &services, &actions](
                               uint64_t client_id, std::string_view payload) {
      HandleClientMessage(*raw, client_id, payload, services, actions);
    });
    services.AddServer(raw);
  }

  if (!services.RunAll()) {
    LogError("Failed to start the server");
    return 1;
  }

  InstallSignalHandlers();

  int64_t tick = 0;
  while (true) {
    if (g_termination_requested.exchange(false)) {
      actions.Stop();
    }
    if (!actions.Execute(tick % kTicksPerSeqStep == 0)) {
      break;
    }
    if (tick % kTicksPerKeepalive == 0) {
      services.BroadcastKeepalive(tick / kTicksPerSeqStep,
                                  actions.GetActionStates());
    }
    ++tick;
    std::this_thread::sleep_for(kTickInterval);
  }

  services.BroadcastKeepalive(tick / kTicksPerSeqStep, {});
  services.StopAll();
  LogInfo("Server stopped");
  return 0;
}

}  // namespace
}  // namespace lwserver

int main(int argc, char** argv) { return lwserver::Run(argc, argv); }
