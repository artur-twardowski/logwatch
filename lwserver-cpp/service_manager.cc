#include "service_manager.h"

#include <chrono>
#include <cstddef>
#include <ctime>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#include "log.h"
#include "logwatch.pb.h"

namespace lwserver {
namespace {

constexpr auto kStartupTimeout = std::chrono::seconds(300);
constexpr auto kStartupPollInterval = std::chrono::milliseconds(100);

struct Timestamp {
  std::string date;
  std::string time;
};

Timestamp CurrentTimestamp() {
  const std::time_t now = std::time(nullptr);
  std::tm local{};
  localtime_r(&now, &local);
  char date[16];
  char clock[16];
  std::strftime(date, sizeof(date), "%Y-%m-%d", &local);
  std::strftime(clock, sizeof(clock), "%H:%M:%S", &local);
  return {date, clock};
}

}  // namespace

void ServiceManager::SetLateJoinBufferSize(std::optional<int64_t> size) {
  if (size) {
    LogInfo("Set late joiners buffer size to {} records", *size);
    late_join_buffer_size_ = *size > 0 ? static_cast<size_t>(*size) : 0;
  } else {
    LogInfo(
        "No late joiners buffer size configured, using default of {} "
        "records",
        late_join_buffer_size_);
  }
}

void ServiceManager::AddServer(TcpServer* server) {
  servers_.push_back(server);
}

bool ServiceManager::RunAll() {
  if (servers_.empty()) {
    LogError("No services to run");
  }
  for (TcpServer* server : servers_) {
    server->Run();
  }

  const auto deadline = std::chrono::steady_clock::now() + kStartupTimeout;
  while (std::chrono::steady_clock::now() < deadline) {
    bool all_active = true;
    for (TcpServer* server : servers_) {
      if (server->HasFailed()) {
        return false;
      }
      all_active = all_active && server->IsActive();
    }
    if (all_active) {
      return true;
    }
    std::this_thread::sleep_for(kStartupPollInterval);
  }
  return false;
}

void ServiceManager::StopAll() {
  for (TcpServer* server : servers_) {
    server->Stop();
  }
}

void ServiceManager::AddToLateJoinBuffer(std::string payload) {
  if (late_join_buffer_size_ == 0) {
    return;
  }
  while (late_join_buffer_.size() >= late_join_buffer_size_) {
    late_join_buffer_.pop_front();
  }
  late_join_buffer_.push_back(std::move(payload));
}

void ServiceManager::BroadcastData(const std::string& endpoint,
                                   const std::string& source,
                                   const std::string& fd,
                                   std::string_view data) {
  std::lock_guard lock(mutex_);
  const Timestamp now = CurrentTimestamp();

  logwatch::ServerMessage message;
  logwatch::DataRecord* record = message.mutable_data();
  record->set_endpoint(endpoint);
  record->set_source(source);
  record->set_fd(fd);
  record->set_data(std::string(data));
  record->set_seq(line_seq_no_);
  record->set_date(now.date);
  record->set_time(now.time);

  std::string payload;
  message.SerializeToString(&payload);
  for (TcpServer* server : servers_) {
    server->Broadcast(payload);
  }
  AddToLateJoinBuffer(payload);
  ++line_seq_no_;
}

void ServiceManager::BroadcastKeepalive(
    int64_t seq, const std::map<std::string, ActionStatus>& actions) {
  std::lock_guard lock(mutex_);

  logwatch::ServerMessage message;
  logwatch::KeepaliveRecord* keepalive = message.mutable_keepalive();
  keepalive->set_seq(seq);
  for (const auto& [name, status] : actions) {
    logwatch::ActionState& entry = (*keepalive->mutable_actions())[name];
    entry.set_register_(status.register_name);
    entry.set_state(status.state);
  }

  std::string payload;
  message.SerializeToString(&payload);
  for (TcpServer* server : servers_) {
    server->Broadcast(payload);
  }
}

void ServiceManager::BroadcastMarker(const std::string& name) {
  std::lock_guard lock(mutex_);
  const Timestamp now = CurrentTimestamp();

  std::string marker_name = name;
  if (marker_name.empty()) {
    marker_name = std::format("MARKER {}", default_marker_no_);
    ++default_marker_no_;
  }

  logwatch::ServerMessage message;
  logwatch::MarkerRecord* record = message.mutable_marker();
  record->set_name(marker_name);
  record->set_date(now.date);
  record->set_time(now.time);

  std::string payload;
  message.SerializeToString(&payload);
  for (TcpServer* server : servers_) {
    server->Broadcast(payload);
  }
  AddToLateJoinBuffer(payload);
}

void ServiceManager::SendLateJoinRecords(TcpServer& server,
                                         uint64_t client_id) {
  std::lock_guard lock(mutex_);
  LogInfo("Sending previous {} lines to {}", late_join_buffer_.size(),
          server.PeerName(client_id));
  for (const std::string& payload : late_join_buffer_) {
    server.Send(client_id, payload);
  }
}

}  // namespace lwserver
