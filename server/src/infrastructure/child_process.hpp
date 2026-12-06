#pragma once
#include <sys/types.h>

#include <string>
#include <vector>

#include "util/result.hpp"

namespace kc {

// A child process with non-blocking stdin/stdout pipes. stderr goes to /dev/null.
class ChildProcess {
 public:
  static Result<ChildProcess> spawn(const std::string& path, const std::vector<std::string>& args);

  ChildProcess(ChildProcess&& o) noexcept;
  ChildProcess& operator=(ChildProcess&& o) noexcept;
  ChildProcess(const ChildProcess&) = delete;
  ChildProcess& operator=(const ChildProcess&) = delete;
  ~ChildProcess();

  int stdinFd() const { return in_; }
  int stdoutFd() const { return out_; }
  pid_t pid() const { return pid_; }
  bool alive() const { return pid_ > 0; }

  // Reads what is available. Returns bytes appended, 0 on EOF, -1 when it would block, -2 on error.
  long readSome(std::string& into);
  // Writes as much as possible. Returns bytes written, -1 would block, -2 error (EPIPE etc.).
  long writeSome(const char* data, size_t n);

  void killAndReap();  // SIGKILL, close pipes, waitpid. Idempotent.

 private:
  ChildProcess() = default;
  pid_t pid_ = -1;
  int in_ = -1;
  int out_ = -1;
};

}  // namespace kc
