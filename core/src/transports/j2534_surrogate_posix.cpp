#include "ecuio/internal.h"

#if ECUIO_HAVE_J2534 && !defined(_WIN32)

#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <new>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "error_detail.h"
#include "j2534_surrogate_client.h"
#include "surrogate_log_names.h"

namespace ecuio_sur_client {
int poll_for(int fd, short events, uint32_t timeout_ms);
}

namespace {

constexpr const char* kExeName = "ecuio-j2534-surrogate";
constexpr const char* kExeEnv = "ECUIO_SURROGATE_EXE";
constexpr int kChildFd = 3;
constexpr int kStatusFd = 4;
constexpr int kAboveStd = 64;
constexpr int kNameTries = 8;
constexpr uint32_t kExecReportMs = 8000;
const int kModuleAnchor = 0;

std::string temp_dir()
{
    const char* t = getenv("TMPDIR");
    std::string dir = (t != nullptr && t[0] == '/') ? t : "/tmp";
    if (dir.back() != '/') {
        dir += '/';
    }
    return dir;
}

void prune_logs(const std::string& dir)
{
    DIR* d = opendir(dir.c_str());
    if (d == nullptr) {
        return;
    }
    std::vector<SurLogFileOf<char>> logs;
    try {
        while (const dirent* e = readdir(d)) {
            struct stat st{};
            if (!sur_log_is_per_spawn_name(e->d_name) ||
                fstatat(dirfd(d), e->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0 ||
                !S_ISREG(st.st_mode)) {
                continue;
            }
            const uint64_t ns =
                static_cast<uint64_t>(st.st_mtim.tv_sec) * 1000000000ull +
                static_cast<uint64_t>(st.st_mtim.tv_nsec);
            logs.push_back(SurLogFileOf<char>{e->d_name, ns});
        }
        for (const std::string& name :
             sur_log_excess_of<char>(std::move(logs), SUR_LOG_KEEP)) {
            (void)unlinkat(dirfd(d), name.c_str(), 0);
        }
    } catch (const std::bad_alloc&) {
    }
    closedir(d);
}

int open_session_log(uint32_t seq, char* path, size_t cap)
{
    path[0] = '\0';
    std::string dir;
    try {
        dir = temp_dir();
        prune_logs(dir);
    } catch (const std::bad_alloc&) {
        return -1;
    }
    uint32_t n = seq;
    for (int i = 0; i < kNameTries; ++i) {
        const int len = snprintf(path, cap, "%secuio-surrogate-%ld-%lu.log",
                                 dir.c_str(), static_cast<long>(getpid()),
                                 static_cast<unsigned long>(n));
        if (len <= 0 || static_cast<size_t>(len) >= cap) {
            break;
        }
        const int fd = open(path,
                            O_WRONLY | O_CREAT | O_EXCL | O_APPEND | O_CLOEXEC |
                                O_NOFOLLOW,
                            0600);
        if (fd >= 0 || errno != EEXIST) {
            if (fd < 0) {
                path[0] = '\0';
            }
            return fd;
        }
        n = static_cast<uint32_t>(
                std::chrono::steady_clock::now().time_since_epoch().count() %
                0x7FFFFFFE) +
            1;
    }
    path[0] = '\0';
    return -1;
}

bool is_program(const std::string& path)
{
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) &&
           access(path.c_str(), X_OK) == 0;
}

std::string dir_of(const std::string& path)
{
    const size_t slash = path.rfind('/');
    return slash == std::string::npos ? std::string()
                                      : path.substr(0, slash + 1);
}

std::string self_exe_dir()
{
    char buf[4096];
    const ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0) {
        return std::string();
    }
    buf[n] = '\0';
    return dir_of(buf);
}

std::string core_module_dir()
{
    Dl_info info{};
    if (dladdr(&kModuleAnchor, &info) == 0 || info.dli_fname == nullptr ||
        info.dli_fname[0] != '/') {
        return std::string();
    }
    return dir_of(info.dli_fname);
}

bool resolve_exe(std::string* out, bool* from_env, std::string* why)
{
    *from_env = false;
    const char* env = getenv(kExeEnv);
    if (env != nullptr && env[0] != '\0') {
        *from_env = true;
        *out = env;
        const size_t slash = out->rfind('/');
        if ((*out)[0] != '/') {
            *why = std::string(kExeEnv) + " is not an absolute path";
        } else if (out->compare(slash + 1, std::string::npos, kExeName) != 0) {
            *why = std::string(kExeEnv) + " does not name " + kExeName;
        } else if (!is_program(*out)) {
            *why = std::string(kExeEnv) + " names no program";
        } else {
            return true;
        }
        return false;
    }
    for (const std::string& dir : {self_exe_dir(), core_module_dir()}) {
        if (!dir.empty() && is_program(dir + kExeName)) {
            *out = dir + kExeName;
            return true;
        }
    }
    *why = "none next to the app";
    return false;
}

void close_from(int first, int last)
{
#ifdef SYS_close_range
    if (syscall(SYS_close_range, static_cast<unsigned>(first),
                static_cast<unsigned>(last), 0u) == 0) {
        return;
    }
#endif
    const long most = sysconf(_SC_OPEN_MAX);
    const int top = most > 0 && most < 65536 ? static_cast<int>(most) : 65536;
    for (int fd = first; fd <= last && fd < top; ++fd) {
        (void)close(fd);
    }
}

[[noreturn]] void child_failed(int report)
{
    const int err = errno;
    (void)!write(report, &err, sizeof(err));
    _exit(127);
}

[[noreturn]] void exec_child(const char* exe, const char* dll, int sock,
                             int status, int log, int null_in, int report,
                             pid_t parent)
{
    (void)prctl(PR_SET_PDEATHSIG, SIGKILL);
    if (getppid() != parent) {
        errno = ESRCH;
        child_failed(report);
    }
    const int out = fcntl(report, F_DUPFD_CLOEXEC, kAboveStd);
    const int s = fcntl(sock, F_DUPFD, kAboveStd);
    const int st = fcntl(status, F_DUPFD, kAboveStd);
    const int l = log >= 0 ? fcntl(log, F_DUPFD, kAboveStd) : -1;
    const int n = null_in >= 0 ? fcntl(null_in, F_DUPFD, kAboveStd) : -1;
    if (out < 0) {
        child_failed(report);
    }
    if (s < 0 || st < 0 || (log >= 0 && l < 0) || (null_in >= 0 && n < 0) ||
        (n >= 0 && dup2(n, 0) < 0) ||
        (l < 0 && (n < 0 || dup2(n, 1) < 0 || dup2(n, 2) < 0)) ||
        (l >= 0 && (dup2(l, 1) < 0 || dup2(l, 2) < 0)) ||
        dup2(s, kChildFd) < 0 || dup2(st, kStatusFd) < 0) {
        child_failed(out);
    }
    close_from(kStatusFd + 1, out - 1);
    close_from(out + 1, 0x7FFFFFFF);
    sigset_t none;
    sigemptyset(&none);
    (void)sigprocmask(SIG_SETMASK, &none, nullptr);
    char fd_arg[] = {static_cast<char>('0' + kChildFd), '\0'};
    char status_arg[] = {static_cast<char>('0' + kStatusFd), '\0'};
    char* const argv[] = {const_cast<char*>(exe), const_cast<char*>(dll),
                          fd_arg, status_arg, nullptr};
    execv(exe, argv);
    child_failed(out);
}

struct start {
    std::string exe;
    std::string dll;
    int child_sock = -1;
    int child_status = -1;
    int status = -1;
    int null_in = -1;
    std::mutex m;
    std::condition_variable cv;
    bool done = false;
    int exec_err = 0;
};

uint32_t code_of(const siginfo_t& info)
{
    if (info.si_code == CLD_EXITED) {
        return static_cast<uint32_t>(info.si_status) & 0xFFu;
    }
    return info.si_code == CLD_KILLED || info.si_code == CLD_DUMPED
               ? 128u + static_cast<uint32_t>(info.si_status)
               : 255u;
}

// trap: the pidfd comes with the child, so a host that reaps it (SIGCHLD ignored, waitpid(-1)) leaves no PID for a kill to reach
pid_t clone_child(int* pidfd)
{
    constexpr long kFlags = 0x00001000L | SIGCHLD;
    *pidfd = -1;
#if defined(__s390__) || defined(__s390x__)
    return static_cast<pid_t>(syscall(SYS_clone, 0L, kFlags, pidfd, 0L, 0L));
#else
    return static_cast<pid_t>(syscall(SYS_clone, kFlags, 0L, pidfd, 0L, 0L));
#endif
}

int wait_pidfd(int pidfd, siginfo_t* info, int options)
{
    const idtype_t kByPidfd = static_cast<idtype_t>(3);
    int r;
    do {
        r = waitid(kByPidfd, static_cast<id_t>(pidfd), info, options);
    } while (r < 0 && errno == EINTR);
    return r;
}

bool pidfd_signaled(int pidfd)
{
#ifdef SYS_pidfd_send_signal
    return syscall(SYS_pidfd_send_signal, pidfd, SIGKILL, nullptr, 0u) == 0;
#else
    (void)pidfd;
    errno = ENOSYS;
    return false;
#endif
}

// trap: kill(pid) only under h->m while waitid sees the child unreaped (the keeper reaps under h->m); a reaped PID can be another process's
void kill_child(ecuio_j2534_sur_handle_t* h)
{
    const int pidfd = h->pidfd;
    if (h->exited || pidfd < 0 || pidfd_signaled(pidfd) || errno == ESRCH ||
        h->pid <= 0) {
        return;
    }
    siginfo_t info{};
    if (wait_pidfd(pidfd, &info, WEXITED | WNOHANG | WNOWAIT) == 0) {
        (void)kill(h->pid, SIGKILL);
    }
}

bool pidfd_waitable(int pidfd)
{
    siginfo_t info{};
    return pidfd >= 0 &&
           (wait_pidfd(pidfd, &info, WEXITED | WNOHANG | WNOWAIT) == 0 ||
            errno == ECHILD);
}

uint32_t reported_code(int status)
{
    unsigned char code = 0;
    if (status < 0 || ecuio_sur_client::poll_for(status, POLLIN, 0) <= 0) {
        return ecuio_sur_client::kExitUnknown;
    }
    ssize_t got;
    do {
        got = read(status, &code, sizeof(code));
    } while (got < 0 && errno == EINTR);
    return got == 1 ? code : ecuio_sur_client::kExitUnknown;
}

void wait_for_exit(ecuio_j2534_sur_handle_t* h, int pidfd, int status)
{
    siginfo_t info{};
    (void)wait_pidfd(pidfd, &info, WEXITED | WNOWAIT);
    const uint32_t reported = reported_code(status);
    {
        std::lock_guard<std::mutex> g(h->m);
        info = siginfo_t{};
        const bool reaped = wait_pidfd(pidfd, &info, WEXITED | WNOHANG) == 0 &&
                            info.si_pid != 0;
        const uint32_t os_code = reaped ? code_of(info) : 0u;
        h->exit_code = reported;
        if (reported == ecuio_sur_client::kExitUnknown && os_code != 0u) {
            h->exit_code = os_code;
        }
        h->exited = true;
    }
    h->cv.notify_all();
}

int read_exec_report(int fd)
{
    int err = 0;
    if (ecuio_sur_client::poll_for(fd, POLLIN, kExecReportMs) <= 0) {
        return 0;
    }
    ssize_t got;
    do {
        got = read(fd, &err, sizeof(err));
    } while (got < 0 && errno == EINTR);
    return got == static_cast<ssize_t>(sizeof(err)) ? err : 0;
}

pid_t start_child(ecuio_j2534_sur_handle_t* h, start* s, int* pidfd,
                  int* exec_err)
{
    int report[2] = {-1, -1};
    if (pipe2(report, O_CLOEXEC) != 0) {
        *exec_err = errno;
        return -1;
    }
    const pid_t parent = getpid();
    const pid_t pid = clone_child(pidfd);
    if (pid == 0) {
        exec_child(s->exe.c_str(), s->dll.c_str(), s->child_sock,
                   s->child_status, h->log, s->null_in, report[1], parent);
    }
    *exec_err = pid < 0 ? errno : 0;
    (void)close(report[1]);
    if (pid > 0 && !pidfd_waitable(*pidfd)) {
        if (*pidfd < 0 || !pidfd_signaled(*pidfd)) {
            (void)kill(pid, SIGKILL);
        }
        if (*pidfd >= 0) {
            (void)close(*pidfd);
            *pidfd = -1;
        }
        (void)waitpid(pid, nullptr, 0);
        *exec_err = ENOSYS;
        (void)close(report[0]);
        return -1;
    }
    if (pid > 0) {
        *exec_err = read_exec_report(report[0]);
    }
    (void)close(report[0]);
    return pid;
}

void keep_child(ecuio_j2534_sur_handle_t* h, start* s)
{
    const int status = s->status;
    int pidfd = -1;
    int exec_err = 0;
    const pid_t pid = start_child(h, s, &pidfd, &exec_err);
    {
        std::lock_guard<std::mutex> g(h->m);
        h->pid = pid > 0 ? pid : 0;
        h->pidfd = pidfd;
    }
    {
        std::lock_guard<std::mutex> g(s->m);
        s->exec_err = pid < 0 && exec_err == 0 ? EAGAIN : exec_err;
        s->done = true;
        s->cv.notify_all();
    }
    if (pid > 0) {
        wait_for_exit(h, pidfd, status);
    }
    if (status >= 0) {
        (void)close(status);
    }
}
}

namespace ecuio_sur_client {

ecuio_status_t spawn(ecuio_j2534_sur_handle_t* h, const char* dll_path,
                     uint32_t dll_arch)
{
    (void)dll_arch;
    static std::atomic<uint32_t> counter{0};
    const uint32_t seq = ++counter;
    h->log = open_session_log(seq, h->log_path, sizeof(h->log_path));

    start s;
    bool exe_from_env = false;
    std::string why;
    try {
        s.dll = dll_path;
        if (!resolve_exe(&s.exe, &exe_from_env, &why)) {
            SUR_LOG(h, "open: no surrogate exe: %s ('%s')\n", why.c_str(),
                    s.exe.c_str());
            ecuio_j2534_sur_close(h);
            ecuio_detail_set("no surrogate (%s): %s", kExeName, why.c_str());
            return ECUIO_ERR_SURROGATE_FAILED;
        }
    } catch (const std::bad_alloc&) {
        ecuio_j2534_sur_close(h);
        return ECUIO_ERR_OUT_OF_MEMORY;
    }

    int pair[2] = {-1, -1};
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair) != 0) {
        const int err = errno;
        SUR_LOG(h, "open: socketpair failed (err=%d)\n", err);
        ecuio_j2534_sur_close(h);
        return spawn_failed("socketpair", static_cast<unsigned long>(err));
    }
    h->sock = pair[0];
    s.child_sock = pair[1];
    int status[2] = {-1, -1};
    if (pipe2(status, O_CLOEXEC) != 0) {
        const int err = errno;
        (void)close(s.child_sock);
        ecuio_j2534_sur_close(h);
        return spawn_failed("the status pipe", static_cast<unsigned long>(err));
    }
    s.status = status[0];
    s.child_status = status[1];
    s.null_in = open("/dev/null", O_RDWR | O_CLOEXEC);
    try {
        h->keeper = std::thread(keep_child, h, &s);
    } catch (const std::system_error&) {
        (void)close(s.status);
        (void)close(s.child_status);
        (void)close(s.child_sock);
        if (s.null_in >= 0) {
            (void)close(s.null_in);
        }
        ecuio_j2534_sur_close(h);
        return spawn_failed("the keeper thread", 0);
    }
    {
        std::unique_lock<std::mutex> g(s.m);
        s.cv.wait(g, [&s] { return s.done; });
    }
    (void)close(s.child_sock);
    (void)close(s.child_status);
    if (s.null_in >= 0) {
        (void)close(s.null_in);
    }
    if (s.exec_err != 0) {
        SUR_LOG(h, "open: exec failed (err=%d) exe='%s'\n", s.exec_err,
                s.exe.c_str());
        ecuio_j2534_sur_close(h);
        return spawn_failed("exec", static_cast<unsigned long>(s.exec_err));
    }
    SUR_LOG(h, "open: child pid %ld, surrogate '%s'%s%s%s, dll '%s'\n",
            static_cast<long>(h->pid), s.exe.c_str(), exe_from_env ? " (" : "",
            exe_from_env ? kExeEnv : "", exe_from_env ? ")" : "", dll_path);
    if (h->log_path[0] != '\0') {
        SUR_LOG(h, "open: log '%s'\n", h->log_path);
    }
    h->pipe_connected = true;
    return ECUIO_OK;
}

int poll_for(int fd, short events, uint32_t timeout_ms)
{
    using clock = std::chrono::steady_clock;
    const clock::time_point until =
        clock::now() + std::chrono::milliseconds(timeout_ms);
    for (;;) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
                              until - clock::now())
                              .count();
        pollfd p{fd, events, 0};
        const int r = poll(&p, 1, left > 0 ? static_cast<int>(left) : 0);
        if (r < 0 && errno == EINTR) {
            continue;
        }
        if (r <= 0) {
            return r;
        }
        return p.revents;
    }
}

bool pipe_write(ecuio_j2534_sur_handle_t* h, const void* buf, uint32_t len,
                uint32_t timeout_ms)
{
    const char* p = static_cast<const char*>(buf);
    uint32_t done = 0;
    while (done < len) {
        const int ev = poll_for(h->sock, POLLOUT, timeout_ms);
        if (ev <= 0 || (ev & POLLOUT) == 0) {
            if (ev == 0) {
                errno = ETIMEDOUT;
            } else if (ev > 0) {
                errno = EPIPE;
            }
            return false;
        }
        const ssize_t n = send(h->sock, p + done, len - done, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            return false;
        }
        done += static_cast<uint32_t>(n);
    }
    return true;
}

pipe_rd pipe_read(ecuio_j2534_sur_handle_t* h, void* buf, uint32_t len,
                  uint32_t timeout_ms, uint32_t* out_got,
                  unsigned long* out_err)
{
    *out_got = 0;
    *out_err = 0;
    const int ev = poll_for(h->sock, POLLIN, timeout_ms);
    if (ev == 0) {
        return pipe_rd::timeout;
    }
    if (ev < 0) {
        *out_err = static_cast<unsigned long>(errno);
        return pipe_rd::os_error;
    }
    ssize_t n;
    do {
        n = recv(h->sock, buf, len, 0);
    } while (n < 0 && errno == EINTR);
    if (n <= 0) {
        *out_err = n == 0 ? static_cast<unsigned long>(EPIPE)
                          : static_cast<unsigned long>(errno);
        return pipe_rd::os_error;
    }
    *out_got = static_cast<uint32_t>(n);
    return *out_got == len ? pipe_rd::ok : pipe_rd::short_read;
}

unsigned long last_error()
{
    return static_cast<unsigned long>(errno);
}

void log_write(const ecuio_j2534_sur_handle_t* h, const char* line, size_t len)
{
    if (h->log < 0) {
        return;
    }
    while (len > 0) {
        const ssize_t n = write(h->log, line, len);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            return;
        }
        line += n;
        len -= static_cast<size_t>(n);
    }
}

void local_stamp(char* out, size_t cap)
{
    timespec ts{};
    (void)clock_gettime(CLOCK_REALTIME, &ts);
    tm t{};
    (void)localtime_r(&ts.tv_sec, &t);
    (void)snprintf(out, cap, "%02d:%02d:%02d.%03ld", t.tm_hour, t.tm_min,
                   t.tm_sec, static_cast<long>(ts.tv_nsec / 1000000));
}

bool has_child(const ecuio_j2534_sur_handle_t* h)
{
    return h->pid > 0;
}

bool child_exited(ecuio_j2534_sur_handle_t* h, uint32_t wait_ms,
                  uint32_t* out_code)
{
    std::unique_lock<std::mutex> g(h->m);
    if (h->pid <= 0) {
        return false;
    }
    if (!h->cv.wait_for(g, std::chrono::milliseconds(wait_ms),
                        [h] { return h->exited; })) {
        return false;
    }
    *out_code = h->exit_code;
    return true;
}

void child_kill(ecuio_j2534_sur_handle_t* h)
{
    std::lock_guard<std::mutex> g(h->m);
    kill_child(h);
}

void release(ecuio_j2534_sur_handle_t* h)
{
    child_kill(h);
    if (h->keeper.joinable()) {
        h->keeper.join();
    }
    if (h->pidfd >= 0) {
        (void)close(h->pidfd);
    }
    if (h->sock >= 0) {
        (void)close(h->sock);
    }
    if (h->log >= 0) {
        (void)close(h->log);
    }
}

}

#endif
