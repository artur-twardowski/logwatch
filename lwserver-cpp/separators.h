// Splits raw endpoint output into events, as configured per endpoint.

#ifndef LWSERVER_CPP_SEPARATORS_H_
#define LWSERVER_CPP_SEPARATORS_H_

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace lwserver {

class Separator {
 public:
  using EventCallback =
      std::function<void(const std::string& fd, std::string_view data)>;

  explicit Separator(EventCallback on_event);
  virtual ~Separator() = default;

  Separator(const Separator&) = delete;
  Separator& operator=(const Separator&) = delete;

  // Thread-safe: output of stdout, stderr and stdin may arrive concurrently.
  void Feed(const std::string& fd, std::string_view data);

 protected:
  virtual void FeedLocked(const std::string& fd, std::string_view data) = 0;
  void Emit(const std::string& fd, std::string_view event);

 private:
  std::mutex mutex_;
  EventCallback on_event_;
};

class ByNewlineSeparator : public Separator {
 public:
  ByNewlineSeparator(bool trim, EventCallback on_event);

 private:
  void FeedLocked(const std::string& fd, std::string_view data) override;

  bool trim_;
  std::map<std::string, std::string> buffers_;
};

class ByBracketsSeparator : public Separator {
 public:
  ByBracketsSeparator(bool trim, EventCallback on_event);

 private:
  // Tracks brace nesting across chunks; an event ends when nesting returns
  // to zero.
  class Analyzer {
   public:
    void Push(std::string_view data, std::vector<std::string>* events);

   private:
    std::string data_;
    int nest_level_ = 0;
  };

  void FeedLocked(const std::string& fd, std::string_view data) override;

  bool trim_;
  std::map<std::string, Analyzer> analyzers_;
};

// Creates the separator for the method name "by-newline" or "by-brackets".
// Terminates the process for an unknown method.
std::unique_ptr<Separator> CreateSeparator(const std::string& method, bool trim,
                                           Separator::EventCallback on_event);

}  // namespace lwserver

#endif  // LWSERVER_CPP_SEPARATORS_H_
