#include "tcp_server.h"

#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "log.h"

namespace lwserver {
namespace {

constexpr int kMaxBindRetries = 60;
constexpr auto kBindRetryDelay = std::chrono::seconds(5);
constexpr int kPollTimeoutMs = 1000;
constexpr size_t kReadChunkSize = 4096;

void SetAddressReuse(int fd) {
  int enable = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &enable, sizeof(enable));
}

bool FillUnixAddress(const std::string& path, sockaddr_un* address) {
  if (path.size() >= sizeof(address->sun_path)) {
    return false;
  }
  std::memset(address, 0, sizeof(*address));
  address->sun_family = AF_UNIX;
  std::memcpy(address->sun_path, path.c_str(), path.size() + 1);
  return true;
}

// Removes a socket file only if no live server is listening on it.
void RemoveStaleSocketFile(const std::string& path) {
  struct stat info {};
  if (stat(path.c_str(), &info) != 0 || !S_ISSOCK(info.st_mode)) {
    return;
  }

  sockaddr_un address{};
  if (!FillUnixAddress(path, &address)) {
    return;
  }
  const int probe = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (probe < 0) {
    return;
  }
  if (connect(probe, reinterpret_cast<sockaddr*>(&address), sizeof(address)) !=
          0 &&
      errno == ECONNREFUSED) {
    LogInfo("Removing stale socket file {}", path);
    unlink(path.c_str());
  }
  close(probe);
}

std::string FormatPeer(const sockaddr_storage& address, socklen_t length) {
  char host[NI_MAXHOST] = {};
  char service[NI_MAXSERV] = {};
  if (getnameinfo(reinterpret_cast<const sockaddr*>(&address), length, host,
                  sizeof(host), service, sizeof(service),
                  NI_NUMERICHOST | NI_NUMERICSERV) != 0) {
    return "unknown";
  }
  return std::format("{}:{}", host, service);
}

// Returns a listening socket bound to host:port, or -1 with errno set.
int BindTcpOnce(const std::string& host, int port) {
  addrinfo hints{};
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* results = nullptr;
  const std::string port_text = std::to_string(port);
  if (getaddrinfo(host.c_str(), port_text.c_str(), &hints, &results) != 0 ||
      results == nullptr) {
    errno = EADDRNOTAVAIL;
    return -1;
  }

  const int fd = socket(results->ai_family,
                        results->ai_socktype | SOCK_NONBLOCK | SOCK_CLOEXEC,
                        results->ai_protocol);
  if (fd < 0) {
    freeaddrinfo(results);
    return -1;
  }
  SetAddressReuse(fd);
  const int bound = bind(fd, results->ai_addr, results->ai_addrlen);
  const int saved_errno = errno;
  freeaddrinfo(results);
  if (bound != 0 || listen(fd, SOMAXCONN) != 0) {
    const int error = bound != 0 ? saved_errno : errno;
    close(fd);
    errno = error;
    return -1;
  }
  return fd;
}

}  // namespace

TcpServer::TcpServer(std::string address, int port)
    : address_(std::move(address)), port_(port), is_unix_(false) {
  OpenWakeupPipe();
}

TcpServer::TcpServer(std::string socket_path)
    : port_(0), socket_path_(std::move(socket_path)), is_unix_(true) {
  OpenWakeupPipe();
}

void TcpServer::OpenWakeupPipe() {
  int fds[2];
  if (pipe2(fds, O_NONBLOCK | O_CLOEXEC) != 0) {
    FatalError("Cannot create a wake-up pipe: {}", std::strerror(errno));
  }
  wakeup_read_fd_ = fds[0];
  wakeup_write_fd_ = fds[1];
}

TcpServer::~TcpServer() {
  Stop();
  close(wakeup_read_fd_);
  close(wakeup_write_fd_);
}

void TcpServer::SetMessageHandler(MessageHandler handler) {
  message_handler_ = std::move(handler);
}

void TcpServer::Run() {
  active_ = true;
  listen_thread_ = std::thread(&TcpServer::ListenWorker, this);
}

void TcpServer::Stop() {
  if (!listen_thread_.joinable()) {
    return;
  }
  LogInfo("Stopping server listening at {}", Endpoint());
  active_ = false;
  Wake();
  listen_thread_.join();
}

bool TcpServer::IsActive() const { return active_ && connected_; }

bool TcpServer::HasFailed() const { return failed_; }

std::string TcpServer::Endpoint() const {
  return is_unix_ ? socket_path_ : std::format("{}:{}", address_, port_);
}

void TcpServer::Broadcast(std::string_view payload) {
  LogDebug("Broadcasting message of {} bytes", payload.size());
  const std::string framed = Frame(payload);
  {
    std::lock_guard lock(mutex_);
    for (auto& [client_id, client] : clients_) {
      LogDebug("... to {}", client.peer);
      client.outbox += framed;
    }
  }
  Wake();
}

void TcpServer::Send(uint64_t client_id, std::string_view payload) {
  {
    std::lock_guard lock(mutex_);
    auto it = clients_.find(client_id);
    if (it == clients_.end()) {
      return;
    }
    LogDebug("Sending to {}: {} bytes", it->second.peer, payload.size());
    it->second.outbox += Frame(payload);
  }
  Wake();
}

std::string TcpServer::PeerName(uint64_t client_id) const {
  std::lock_guard lock(mutex_);
  auto it = clients_.find(client_id);
  return it == clients_.end() ? std::string() : it->second.peer;
}

void TcpServer::ListenWorker() {
  listen_fd_ = is_unix_ ? BindUnix() : BindTcp();
  if (listen_fd_ < 0) {
    failed_ = true;
    active_ = false;
    return;
  }
  connected_ = true;

  while (active_) {
    std::vector<pollfd> fds;
    std::vector<uint64_t> client_ids;
    fds.push_back({listen_fd_, POLLIN, 0});
    fds.push_back({wakeup_read_fd_, POLLIN, 0});
    {
      std::lock_guard lock(mutex_);
      for (const auto& [client_id, client] : clients_) {
        short events = POLLIN;
        if (!client.outbox.empty()) {
          events |= POLLOUT;
        }
        fds.push_back({client.fd, events, 0});
        client_ids.push_back(client_id);
      }
    }

    if (poll(fds.data(), fds.size(), kPollTimeoutMs) < 0) {
      if (errno == EINTR) {
        continue;
      }
      LogError("poll() failed: {}", std::strerror(errno));
      break;
    }

    if (fds[1].revents & POLLIN) {
      DrainWakeupPipe();
    }
    if (fds[0].revents & POLLIN) {
      AcceptClients();
    }
    for (size_t i = 0; i < client_ids.size(); ++i) {
      if (fds[i + 2].revents != 0) {
        ServeClient(client_ids[i], fds[i + 2].revents);
      }
    }
  }

  LogInfo("Closing");
  CloseAllClients();
  close(listen_fd_);
  listen_fd_ = -1;
  if (is_unix_) {
    unlink(socket_path_.c_str());
  }
}

int TcpServer::BindTcp() {
  const std::string host = address_.empty() ? "127.0.0.1" : address_;
  LogInfo("Trying to bind port {}", port_);

  for (int attempt = 0; active_; ++attempt) {
    const int fd = BindTcpOnce(host, port_);
    if (fd >= 0) {
      LogInfo("Listening on TCP port {}", port_);
      return fd;
    }
    const int saved_errno = errno;
    if (attempt >= kMaxBindRetries) {
      LogError("Giving up");
      return -1;
    }
    LogWarning("Cannot listen on port {}: {}, retrying in 5 seconds", port_,
               std::strerror(saved_errno));
    std::this_thread::sleep_for(kBindRetryDelay);
  }
  return -1;
}

int TcpServer::BindUnix() {
  RemoveStaleSocketFile(socket_path_);

  sockaddr_un address{};
  if (!FillUnixAddress(socket_path_, &address)) {
    LogError("Could not open socket file {}: path is too long", socket_path_);
    return -1;
  }
  const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  if (fd < 0) {
    LogError("Could not open socket file {}: {}", socket_path_,
             std::strerror(errno));
    return -1;
  }
  if (bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 ||
      listen(fd, SOMAXCONN) != 0) {
    LogError("Could not open socket file {}: {}", socket_path_,
             std::strerror(errno));
    close(fd);
    return -1;
  }
  LogInfo("Listening on socket file {}", socket_path_);
  return fd;
}

void TcpServer::AcceptClients() {
  while (true) {
    sockaddr_storage peer_address{};
    socklen_t length = sizeof(peer_address);
    const int fd =
        accept4(listen_fd_, reinterpret_cast<sockaddr*>(&peer_address), &length,
                SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (fd < 0) {
      if (errno == EINTR) {
        continue;
      }
      if (errno != EAGAIN && errno != EWOULDBLOCK) {
        LogError("Cannot accept a connection: {}", std::strerror(errno));
      }
      return;
    }

    // UNIX peers have no address, so a sequence number identifies them.
    const std::string peer = is_unix_ ? std::format("unix:{}", ++unix_peer_seq_)
                                      : FormatPeer(peer_address, length);
    LogInfo("Received a connection from {}", peer);

    Client client;
    client.fd = fd;
    client.peer = peer;
    std::lock_guard lock(mutex_);
    clients_.emplace(next_client_id_++, std::move(client));
  }
}

void TcpServer::ServeClient(uint64_t client_id, short revents) {
  // Only the listening thread adds or removes clients, so the descriptor and
  // decoder stay valid while the lock is released.
  int fd = -1;
  FrameDecoder* decoder = nullptr;
  {
    std::lock_guard lock(mutex_);
    auto it = clients_.find(client_id);
    if (it == clients_.end()) {
      return;
    }
    fd = it->second.fd;
    decoder = &it->second.decoder;
  }

  if (revents & (POLLIN | POLLHUP | POLLERR)) {
    char chunk[kReadChunkSize];
    const ssize_t received = recv(fd, chunk, sizeof(chunk), 0);
    const bool spurious =
        received < 0 &&
        (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR);
    if (received <= 0 && !spurious) {
      LogInfo("Closing connection from {}", PeerName(client_id));
      RemoveClient(client_id);
      return;
    }
    if (received > 0) {
      LogDebug("Received {} bytes", received);
      for (const std::string& payload :
           decoder->Feed(std::string_view(chunk, received))) {
        if (message_handler_) {
          message_handler_(client_id, payload);
        }
      }
    }
  }

  if (revents & POLLOUT) {
    bool broken = false;
    {
      std::lock_guard lock(mutex_);
      auto it = clients_.find(client_id);
      if (it != clients_.end() && !it->second.outbox.empty()) {
        std::string& outbox = it->second.outbox;
        const ssize_t sent =
            send(fd, outbox.data(), outbox.size(), MSG_NOSIGNAL);
        if (sent >= 0) {
          outbox.erase(0, sent);
          LogDebug("Sent {} bytes, {} bytes remaining", sent, outbox.size());
        } else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
          LogError("Exception on sending: {}", std::strerror(errno));
          broken = true;
        }
      }
    }
    if (broken) {
      RemoveClient(client_id);
    }
  }
}

void TcpServer::RemoveClient(uint64_t client_id) {
  std::lock_guard lock(mutex_);
  auto it = clients_.find(client_id);
  if (it == clients_.end()) {
    return;
  }
  close(it->second.fd);
  clients_.erase(it);
}

// Makes a best-effort attempt to flush queued data, so the final keepalive
// reaches clients, and then closes every connection.
void TcpServer::CloseAllClients() {
  std::lock_guard lock(mutex_);
  for (auto& [client_id, client] : clients_) {
    if (!client.outbox.empty()) {
      send(client.fd, client.outbox.data(), client.outbox.size(), MSG_NOSIGNAL);
    }
    close(client.fd);
  }
  clients_.clear();
}

void TcpServer::DrainWakeupPipe() {
  char buffer[64];
  while (read(wakeup_read_fd_, buffer, sizeof(buffer)) > 0) {
  }
}

void TcpServer::Wake() {
  const char byte = 0;
  [[maybe_unused]] const ssize_t written = write(wakeup_write_fd_, &byte, 1);
}

}  // namespace lwserver
