// Listening server for logwatch clients, on a TCP port or a UNIX socket file.

#ifndef LWSERVER_CPP_TCP_SERVER_H_
#define LWSERVER_CPP_TCP_SERVER_H_

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

#include "framing.h"

namespace lwserver {

class TcpServer {
 public:
  using MessageHandler =
      std::function<void(uint64_t client_id, std::string_view payload)>;

  // Listens on a TCP port. An empty address means 127.0.0.1.
  TcpServer(std::string address, int port);
  // Listens on a UNIX socket file.
  explicit TcpServer(std::string socket_path);
  ~TcpServer();

  TcpServer(const TcpServer&) = delete;
  TcpServer& operator=(const TcpServer&) = delete;

  void SetMessageHandler(MessageHandler handler);
  void Run();
  void Stop();
  bool IsActive() const;
  bool HasFailed() const;

  void Broadcast(std::string_view payload);
  void Send(uint64_t client_id, std::string_view payload);
  std::string PeerName(uint64_t client_id) const;

 private:
  struct Client {
    int fd = -1;
    std::string peer;
    FrameDecoder decoder;
    std::string outbox;
  };

  std::string Endpoint() const;
  void OpenWakeupPipe();
  void ListenWorker();
  int BindTcp();
  int BindUnix();
  void AcceptClients();
  void ServeClient(uint64_t client_id, short revents);
  void RemoveClient(uint64_t client_id);
  void CloseAllClients();
  void DrainWakeupPipe();
  void Wake();

  std::string address_;
  int port_;
  std::string socket_path_;
  bool is_unix_;

  std::atomic<bool> active_{false};
  std::atomic<bool> connected_{false};
  std::atomic<bool> failed_{false};
  MessageHandler message_handler_;
  std::thread listen_thread_;

  // Used by the listening thread to wake up from poll() when another
  // thread queues outgoing data or requests a stop.
  int wakeup_read_fd_ = -1;
  int wakeup_write_fd_ = -1;

  // Accessed only by the listening thread.
  int listen_fd_ = -1;
  uint64_t unix_peer_seq_ = 0;

  mutable std::mutex mutex_;
  uint64_t next_client_id_ = 1;
  std::map<uint64_t, Client> clients_;
};

}  // namespace lwserver

#endif  // LWSERVER_CPP_TCP_SERVER_H_
