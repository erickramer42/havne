#include <dlfcn.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "surrogate_host.h"

namespace {
constexpr int kPipeFd = 3;
constexpr int kStatusFd = 4;
void* g_library = nullptr;
}

bool host_read(void* buf, size_t len, size_t* got)
{
    ssize_t n;
    do {
        n = read(kPipeFd, buf, len);
    } while (n < 0 && errno == EINTR);
    if (n <= 0) {
        return false;
    }
    *got = static_cast<size_t>(n);
    return true;
}

bool host_write(const void* buf, size_t len)
{
    const char* p = static_cast<const char*>(buf);
    while (len > 0) {
        const ssize_t n = send(kPipeFd, p, len, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            return false;
        }
        p += n;
        len -= static_cast<size_t>(n);
    }
    return true;
}

void host_line(const char* line, size_t len)
{
    while (len > 0) {
        const ssize_t n = write(STDERR_FILENO, line, len);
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

void host_stamp(char* out, size_t cap)
{
    timespec ts{};
    (void)clock_gettime(CLOCK_REALTIME, &ts);
    tm t{};
    (void)localtime_r(&ts.tv_sec, &t);
    (void)snprintf(out, cap, "%02d:%02d:%02d.%03ld", t.tm_hour, t.tm_min,
                   t.tm_sec, static_cast<long>(ts.tv_nsec / 1000000));
}

bool host_env(const char* name, char* buf, size_t cap)
{
    const char* v = getenv(name);
    if (v == nullptr || v[0] == '\0' || strlen(v) >= cap) {
        return false;
    }
    memcpy(buf, v, strlen(v) + 1);
    return true;
}

void* host_symbol(const char* name)
{
    return dlsym(g_library, name);
}

void host_unload()
{
    (void)dlclose(g_library);
    (void)close(kPipeFd);
}

namespace {
int load_and_serve(const char* library)
{
    stage("pipe connected");
    surrogate_read_knobs();
    g_library = dlopen(library, RTLD_NOW | RTLD_LOCAL);
    if (g_library == nullptr) {
        const char* why = dlerror();
        stage("dlopen failed for '%s' (%s)", library,
              why != nullptr ? why : "no reason given");
        return 4;
    }
    return surrogate_serve();
}
}

int main(int argc, char* argv[])
{
    const bool args_ok =
        argc >= 4 && strcmp(argv[2], "3") == 0 && strcmp(argv[3], "4") == 0;
    const int code = args_ok ? load_and_serve(argv[1]) : 1;
    const unsigned char reported = static_cast<unsigned char>(code);
    (void)!write(kStatusFd, &reported, sizeof(reported));
    return code;
}
