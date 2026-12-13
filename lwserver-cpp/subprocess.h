// Runs an endpoint or action command and relays its input and output.

#ifndef LWSERVER_CPP_SUBPROCESS_H_
#define LWSERVER_CPP_SUBPROCESS_H_

#include <sys/types.h>

#include <atomic>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace lwserver {

class Subprocess {
 public:
  using DataCallback =
      std::function<void(const std::string& fd, std::string_view data)>;
  using FinishedCallback = std::function<void(int exit_code)>;

  Subprocess(std::string command_line, std::string action_name,
             DataCallback on_data);
  ~Subprocess();

  Subprocess(const Subprocess&) = delete;
  Subprocess& operator=(const Subprocess&) = delete;

  // Must be called before Run().
  void SetCommandFinishedCallback(FinishedCallback callback);
  void Run();
  // Sends SIGTERM to the process group of the command, if it is running.
  void Stop();
  // Queues data to be written to the command's stdin.
  void Send(std::string data);

 private:
  void Worker();
  void ReceiveLines(int fd, const std::string& stream);
  void EmitLines(const std::string& stream, std::string* pending,
                 bool end_of_stream);
  void SendQueuedInput(int fd);
  void NotifyFinished(int exit_code);

  const std::string command_line_;
  const std::string action_name_;
  DataCallback on_data_;
  FinishedCallback on_finished_;
  std::thread worker_;

  std::mutex state_mutex_;
  pid_t pid_ = -1;

  std::mutex input_mutex_;
  std::deque<std::string> input_queue_;

  std::atomic<bool> process_exited_{false};
};

}  // namespace lwserver

#endif  // LWSERVER_CPP_SUBPROCESS_H_
