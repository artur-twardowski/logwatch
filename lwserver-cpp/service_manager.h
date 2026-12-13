// Fans out records (data, markers, keepalives) to all connected servers.

#ifndef LWSERVER_CPP_SERVICE_MANAGER_H_
#define LWSERVER_CPP_SERVICE_MANAGER_H_

#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "tcp_server.h"

namespace lwserver {

struct ActionStatus {
  std::string register_name;
  int state = 0;
};

class ServiceManager {
 public:
  void SetLateJoinBufferSize(std::optional<int64_t> size);
  // The manager does not own the server.
  void AddServer(TcpServer* server);
  // Starts all servers. Returns false if one fails or none becomes active.
  bool RunAll();
  void StopAll();

  void BroadcastData(const std::string& endpoint, const std::string& source,
                     const std::string& fd, std::string_view data);
  void BroadcastKeepalive(int64_t seq,
                          const std::map<std::string, ActionStatus>& actions);
  void BroadcastMarker(const std::string& name);
  void SendLateJoinRecords(TcpServer& server, uint64_t client_id);

 private:
  void AddToLateJoinBuffer(std::string payload);

  std::mutex mutex_;
  std::vector<TcpServer*> servers_;
  int64_t line_seq_no_ = 0;
  int64_t default_marker_no_ = 1;
  std::deque<std::string> late_join_buffer_;
  size_t late_join_buffer_size_ = 256;
};

}  // namespace lwserver

#endif  // LWSERVER_CPP_SERVICE_MANAGER_H_
