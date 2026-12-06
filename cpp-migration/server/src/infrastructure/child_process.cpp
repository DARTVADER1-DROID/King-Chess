#include "infrastructure/child_process.hpp"

#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <mutex>

namespace kc {

Result<ChildProcess> ChildProcess::spawn(const std::string& path, const std::vector<std::string>& args) {
  static std::once_flag once;
  std::call_once(once, [] { signal(SIGPIPE, SIG_IGN); });  // write errors surface as EPIPE, never as a signal

  int inPipe[2], outPipe[2];
  if (pipe2(inPipe, O_CLOEXEC) != 0) return makeError("SPAWN_FAILED", std::string("pipe: ") + std::strerror(errno));
  if (pipe2(outPipe, O_CLOEXEC) != 0) {
    close(inPipe[0]); close(inPipe[1]);
    return makeError("SPAWN_FAILED", std::string("pipe: ") + std::strerror(errno));
  }
  std::vector<char*> argv;
  std::string p = path;
  argv.push_back(p.data());
  std::vector<std::string> copy = args;
  for (auto& a : copy) argv.push_back(a.data());
  argv.push_back(nullptr);

  int errPipe[2];  // reports exec failure to the parent
  if (pipe2(errPipe, O_CLOEXEC) != 0) {
    close(inPipe[0]); close(inPipe[1]); close(outPipe[0]); close(outPipe[1]);
    return makeError("SPAWN_FAILED", "pipe failed");
  }
  pid_t pid = fork();
  if (pid < 0) {
    close(inPipe[0]); close(inPipe[1]); close(outPipe[0]); close(outPipe[1]); close(errPipe[0]); close(errPipe[1]);
    return makeError("SPAWN_FAILED", std::string("fork: ") + std::strerror(errno));
  }
  if (pid == 0) {
    dup2(inPipe[0], 0);
    dup2(outPipe[1], 1);
    int devnull = open("/dev/null", O_WRONLY);
    if (devnull >= 0) dup2(devnull, 2);
    execvp(argv[0], argv.data());
    int e = errno;
    ssize_t w = write(errPipe[1], &e, sizeof e);
    (void)w;
    _exit(127);
  }
  close(inPipe[0]);
  close(outPipe[1]);
  close(errPipe[1]);
  int childErrno = 0;
  ssize_t n = read(errPipe[0], &childErrno, sizeof childErrno);  // EOF when exec succeeded (CLOEXEC)
  close(errPipe[0]);
  if (n == static_cast<ssize_t>(sizeof childErrno)) {
    close(inPipe[1]); close(outPipe[0]);
    waitpid(pid, nullptr, 0);
    return makeError("SPAWN_FAILED", "cannot execute " + path + ": " + std::strerror(childErrno));
  }
  fcntl(inPipe[1], F_SETFL, fcntl(inPipe[1], F_GETFL) | O_NONBLOCK);
  fcntl(outPipe[0], F_SETFL, fcntl(outPipe[0], F_GETFL) | O_NONBLOCK);
  ChildProcess c;
  c.pid_ = pid;
  c.in_ = inPipe[1];
  c.out_ = outPipe[0];
  return c;
}

ChildProcess::ChildProcess(ChildProcess&& o) noexcept : pid_(o.pid_), in_(o.in_), out_(o.out_) { o.pid_ = -1; o.in_ = o.out_ = -1; }

ChildProcess& ChildProcess::operator=(ChildProcess&& o) noexcept {
  if (this != &o) {
    killAndReap();
    pid_ = o.pid_; in_ = o.in_; out_ = o.out_;
    o.pid_ = -1; o.in_ = o.out_ = -1;
  }
  return *this;
}

ChildProcess::~ChildProcess() { killAndReap(); }

long ChildProcess::readSome(std::string& into) {
  char buf[8192];
  ssize_t n = read(out_, buf, sizeof buf);
  if (n > 0) { into.append(buf, static_cast<size_t>(n)); return n; }
  if (n == 0) return 0;
  if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return -1;
  return -2;
}

long ChildProcess::writeSome(const char* data, size_t n) {
  ssize_t w = write(in_, data, n);
  if (w >= 0) return w;
  if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return -1;
  return -2;
}

void ChildProcess::killAndReap() {
  if (in_ >= 0) { close(in_); in_ = -1; }
  if (out_ >= 0) { close(out_); out_ = -1; }
  if (pid_ > 0) {
    kill(pid_, SIGKILL);
    int status;
    while (waitpid(pid_, &status, 0) < 0 && errno == EINTR) {}
    pid_ = -1;
  }
}

}  // namespace kc
