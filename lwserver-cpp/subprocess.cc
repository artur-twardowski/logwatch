#include "subprocess.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#include "log.h"

namespace lwserver {
namespace {

constexpr auto kInputPollInterval = std::chrono::milliseconds(10);
constexpr size_t kReadChunkSize = 4096;

struct Pipe {
  int read_end = -1;
  int write_end = -1;
};

bool OpenPipe(Pipe* pipe) {
  int fds[2];
  if (pipe2(fds, O_CLOEXEC) != 0) {
    return false;
  }
  pipe->read_end = fds[0];
  pipe->write_end = fds[1];
  return true;
}

void ClosePipe(Pipe* pipe) {
  if (pipe->read_end >= 0) {
    close(pipe->read_end);
    pipe->read_end = -1;
  }
  if (pipe->write_end >= 0) {
    close(pipe->write_end);
    pipe->write_end = -1;
  }
}

bool WriteAll(int fd, std::string_view data) {
  while (!data.empty()) {
    const ssize_t written = write(fd, data.data(), data.size());
    if (written < 0) {
      if (errno == EINTR) {
        continue;
      }
      return false;
    }
    data.remove_prefix(written);
  }
  return true;
}

// Follows the shell convention used by the Python server: a signal death is
// reported as a negative number.
int ExitCodeOf(int status) {
  if (WIFEXITED(status)) {
    return WEXITSTATUS(status);
  }
  if (WIFSIGNALED(status)) {
    return -WTERMSIG(status);
  }
  return -1;
}

}  // namespace

Subprocess::Subprocess(std::string command_line, std::string action_name,
                       DataCallback on_data)
    : command_line_(std::move(command_line)),
      action_name_(std::move(action_name)),
      on_data_(std::move(on_data)) {}

Subprocess::~Subprocess() {
  if (worker_.joinable()) {
    worker_.join();
  }
}

void Subprocess::SetCommandFinishedCallback(FinishedCallback callback) {
  on_finished_ = std::move(callback);
}

void Subprocess::Run() {
  worker_ = std::thread([this] { Worker(); });
}

void Subprocess::Stop() {
  std::lock_guard lock(state_mutex_);
  if (pid_ <= 0) {
    return;
  }
  if (killpg(pid_, SIGTERM) == 0) {
    LogInfo("{}: sent signal TERM", action_name_);
  } else if (errno == ESRCH) {
    LogDebug("{}: process has already ended", action_name_);
  } else {
    LogError("{}: {}", action_name_, std::strerror(errno));
  }
}

void Subprocess::Send(std::string data) {
  std::lock_guard lock(input_mutex_);
  input_queue_.push_back(std::move(data));
}

void Subprocess::Worker() {
  LogInfo("&{}: running command: {}", action_name_, command_line_);

  Pipe stdin_pipe;
  Pipe stdout_pipe;
  Pipe stderr_pipe;
  if (!OpenPipe(&stdin_pipe) || !OpenPipe(&stdout_pipe) ||
      !OpenPipe(&stderr_pipe)) {
    LogError("{}: cannot create pipes: {}", action_name_, std::strerror(errno));
    ClosePipe(&stdin_pipe);
    ClosePipe(&stdout_pipe);
    ClosePipe(&stderr_pipe);
    NotifyFinished(-1);
    return;
  }

  // Everything the child needs is prepared before fork(), since only
  // async-signal-safe calls are allowed between fork() and exec().
  char* const argv[] = {const_cast<char*>("sh"), const_cast<char*>("-c"),
                        const_cast<char*>(command_line_.c_str()), nullptr};
  const pid_t pid = fork();
  if (pid < 0) {
    LogError("{}: cannot fork: {}", action_name_, std::strerror(errno));
    ClosePipe(&stdin_pipe);
    ClosePipe(&stdout_pipe);
    ClosePipe(&stderr_pipe);
    NotifyFinished(-1);
    return;
  }

  if (pid == 0) {
    // A process group of its own lets Stop() signal the whole command.
    setpgid(0, 0);
    signal(SIGPIPE, SIG_DFL);
    dup2(stdin_pipe.read_end, STDIN_FILENO);
    dup2(stdout_pipe.write_end, STDOUT_FILENO);
    dup2(stderr_pipe.write_end, STDERR_FILENO);
    execv("/bin/sh", argv);
    _exit(127);
  }

  // The parent sets the group as well, so Stop() cannot race with the child.
  setpgid(pid, pid);
  close(stdin_pipe.read_end);
  close(stdout_pipe.write_end);
  close(stderr_pipe.write_end);
  stdin_pipe.read_end = -1;
  stdout_pipe.write_end = -1;
  stderr_pipe.write_end = -1;

  {
    std::lock_guard lock(state_mutex_);
    pid_ = pid;
  }
  LogInfo("{}: PID {}", action_name_, pid);

  std::thread stdout_reader(
      [this, fd = stdout_pipe.read_end] { ReceiveLines(fd, "stdout"); });
  std::thread stderr_reader(
      [this, fd = stderr_pipe.read_end] { ReceiveLines(fd, "stderr"); });
  std::thread stdin_writer(
      [this, fd = stdin_pipe.write_end] { SendQueuedInput(fd); });

  int status = 0;
  pid_t waited;
  do {
    waited = waitpid(pid, &status, 0);
  } while (waited < 0 && errno == EINTR);
  const int exit_code = waited < 0 ? -1 : ExitCodeOf(status);

  {
    std::lock_guard lock(state_mutex_);
    pid_ = -1;
  }
  process_exited_ = true;

  stdin_writer.join();
  close(stdin_pipe.write_end);
  stdin_pipe.write_end = -1;
  stdout_reader.join();
  stderr_reader.join();

  LogInfo("{}: command returned with exit code {}", action_name_, exit_code);
  NotifyFinished(exit_code);
}

void Subprocess::ReceiveLines(int fd, const std::string& stream) {
  std::string pending;
  char chunk[kReadChunkSize];
  bool end_of_stream = false;
  while (!end_of_stream) {
    const ssize_t received = read(fd, chunk, sizeof(chunk));
    if (received < 0 && errno == EINTR) {
      continue;
    }
    end_of_stream = received <= 0;
    if (!end_of_stream) {
      pending.append(chunk, received);
    }
    EmitLines(stream, &pending, end_of_stream);
  }
  close(fd);
  LogInfo("Receiver thread finished for fd={}", stream);
}

// Splits output the way Python's universal newlines did: "\n", "\r" and
// "\r\n" all end a line, which is emitted with a single "\n".
void Subprocess::EmitLines(const std::string& stream, std::string* pending,
                           bool end_of_stream) {
  size_t line_start = 0;
  for (size_t i = 0; i < pending->size(); ++i) {
    const char c = (*pending)[i];
    if (c == '\n') {
      on_data_(stream, pending->substr(line_start, i - line_start) + '\n');
      line_start = i + 1;
    } else if (c == '\r') {
      // A trailing '\r' may be the first half of "\r\n", so wait for more.
      if (i + 1 == pending->size() && !end_of_stream) {
        break;
      }
      on_data_(stream, pending->substr(line_start, i - line_start) + '\n');
      if (i + 1 < pending->size() && (*pending)[i + 1] == '\n') {
        ++i;
      }
      line_start = i + 1;
    }
  }
  if (end_of_stream && line_start < pending->size()) {
    on_data_(stream, pending->substr(line_start));
    line_start = pending->size();
  }
  pending->erase(0, line_start);
}

void Subprocess::SendQueuedInput(int fd) {
  while (!process_exited_) {
    std::optional<std::string> input;
    {
      std::lock_guard lock(input_mutex_);
      if (!input_queue_.empty()) {
        input = std::move(input_queue_.front());
        input_queue_.pop_front();
      }
    }
    if (!input) {
      std::this_thread::sleep_for(kInputPollInterval);
      continue;
    }
    if (!WriteAll(fd, *input)) {
      LogDebug("{}: cannot write to stdin", action_name_);
    }
    on_data_("stdin", *input);
  }
  LogInfo("Sender thread finished");
}

void Subprocess::NotifyFinished(int exit_code) {
  if (on_finished_) {
    on_finished_(exit_code);
  }
}

}  // namespace lwserver
