#include "ecuio/j2534_surrogate.h"
#include "ecuio/core.h"
#include "ecuio/j2534.h"
#include "ecuio/j2534_ptypes.h"
#include "ecuio/surrogate_protocol.h"
#include "ecuio/sur_fingerprint.h"

#include <cstring>
#include <cstdint>
#include <new>
#include <cstdlib>

#include "ecuio/internal.h"

#if ECUIO_HAVE_J2534

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#endif
#include <cstdarg>
#include <cstdio>
#include <cwchar>

#ifdef _WIN32
#include "win_utf8.h"
#endif
#include "bounded_text.h"
#include "error_detail.h"
#include "j2534_sur_reply.h"
#include "j2534_surrogate_client.h"
#ifdef _WIN32
#include "j2534_surrogate_log.h"
#endif

using ecuio_sur_client::child_exited;
using ecuio_sur_client::child_kill;
using ecuio_sur_client::fetch_vendor_text;
using ecuio_sur_client::take_request_id;
using ecuio_sur_client::transact;

namespace {

#ifdef _WIN32

/* One surrogate per DLL architecture (ADR-0025): x86, and x64, which also
 * hosts a PE for any other machine so Windows answers it as the app's own
 * process would. Each has its own relocation variable. */
struct SurrogateExe {
    const wchar_t* name;
    const char* name8;
    const wchar_t* env;
    const char* env8;
};
constexpr SurrogateExe kX86Surrogate = {
    L"ecuio-j2534-surrogate.exe", "ecuio-j2534-surrogate.exe",
    L"ECUIO_SURROGATE_EXE", "ECUIO_SURROGATE_EXE"};
constexpr SurrogateExe kX64Surrogate = {
    L"ecuio-j2534-surrogate-x64.exe", "ecuio-j2534-surrogate-x64.exe",
    L"ECUIO_SURROGATE_X64_EXE", "ECUIO_SURROGATE_X64_EXE"};

const SurrogateExe& surrogate_for(uint32_t dll_arch)
{
    return dll_arch == ECUIO_DLL_ARCH_X86 ? kX86Surrogate : kX64Surrogate;
}
/* The child's startup, from resuming it to its pipe connecting: fixed,
 * so a test that shrinks the open's window can't fail on a slow start */
constexpr DWORD kStartupTimeoutMs = 8000;

/* The surrogate exe: its variable (ECUIO_SURROGATE_EXE or
 * ECUIO_SURROGATE_X64_EXE) when set, else the one next to the running exe.
 * The variable only relocates: an absolute path to an existing file of that
 * surrogate's name, so it can't start another program, and the path is
 * always logged. The file must exist either way, so a missing copy says
 * so. On failure, why says what was wrong. */
bool resolve_exe_path(const SurrogateExe& sur, wchar_t* out, size_t cap,
                      bool* from_env, char* why, size_t why_cap)
{
    *from_env = false;
    const DWORD n = GetEnvironmentVariableW(sur.env, out,
                                            static_cast<DWORD>(cap));
    if (n > 0) {
        *from_env = true;
        if (n >= cap) {
            snprintf(why, why_cap, "%s is too long", sur.env8);
            return false;
        }
        if (!ecuio_is_absolute_path(out)) {
            snprintf(why, why_cap, "%s is not an absolute path", sur.env8);
            return false;
        }
        /* The last separator starts the file name. */
        const wchar_t* sep = wcsrchr(out, L'\\');
        const wchar_t* fwd = wcsrchr(out, L'/');
        if (fwd != nullptr && (sep == nullptr || fwd > sep)) sep = fwd;
        if (_wcsicmp(sep + 1, sur.name) != 0) {
            snprintf(why, why_cap, "%s does not name %s", sur.env8, sur.name8);
            return false;
        }
        const DWORD attr = GetFileAttributesW(out);
        if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            snprintf(why, why_cap, "%s names no file", sur.env8);
            return false;
        }
        return true;
    }
    wchar_t self[MAX_PATH] = {};
    const DWORD sn = GetModuleFileNameW(nullptr, self, MAX_PATH);
    const wchar_t* slash = wcsrchr(self, L'\\');
    if (sn == 0 || sn >= MAX_PATH || slash == nullptr) {
        snprintf(why, why_cap, "the app's own path is unavailable");
        return false;
    }
    const size_t dir = static_cast<size_t>(slash - self) + 1;
    if (dir + wcslen(sur.name) + 1 > cap) {
        snprintf(why, why_cap, "the app's path is too long");
        return false;
    }
    wmemcpy(out, self, dir);
    wcscpy_s(out + dir, cap - dir, sur.name);
    const DWORD attr = GetFileAttributesW(out);
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        snprintf(why, why_cap, "none next to the app");
        return false;
    }
    return true;
}

/* A pipe name no other process can predict (FILE_FLAG_FIRST_PIPE_INSTANCE
 * would make a squatter fail the spawn). The pid and sequence stay in the
 * name for whoever reads a log. */
bool make_pipe_name(LONG seq, char* out, size_t cap)
{
    uint8_t rnd[16];
    if (!BCRYPT_SUCCESS(BCryptGenRandom(nullptr, rnd, sizeof(rnd),
                                        BCRYPT_USE_SYSTEM_PREFERRED_RNG))) {
        return false;
    }
    size_t at = 0;
    ecuio_append_text(out, cap, at, "\\\\.\\pipe\\ecuio-j2534-%lu-%ld-",
                      GetCurrentProcessId(), seq);
    for (uint8_t b : rnd) {
        if (at + 3 > cap) {
            return false;
        }
        ecuio_append_text(out, cap, at, "%02x", b);
    }
    return at > 0;
}

#endif /* _WIN32 */

constexpr uint32_t kOpenTimeoutMs_default = 8000;

#ifdef _WIN32
constexpr const char* kLoadStage = "LoadLibraryEx of the vendor DLL failed";
constexpr const char* kErrorWord = "Windows error";
constexpr const char* kLogPlace = "%TEMP%";
constexpr const char* kRebuild = "rebuild build-win32, then build";
#else
constexpr const char* kLoadStage = "dlopen of the vendor library failed";
constexpr const char* kErrorWord = "error";
constexpr const char* kLogPlace = "$TMPDIR or /tmp";
constexpr const char* kRebuild = "rebuild the surrogate with the app";
#endif

uint32_t open_timeout_ms()
{
    char buf[32] = {};
#ifdef _WIN32
    const DWORD n =
        GetEnvironmentVariableA("ECUIO_SUR_OPEN_MS", buf, sizeof(buf));
#else
    const char* env = getenv("ECUIO_SUR_OPEN_MS");
    const size_t n = env != nullptr ? strlen(env) : 0;
    if (n < sizeof(buf) && env != nullptr) {
        memcpy(buf, env, n + 1);
    }
#endif
    if (n > 0 && n < sizeof(buf)) {
        const uint32_t v = static_cast<uint32_t>(strtoul(buf, nullptr, 10));
        if (v >= 100) {
            return v;
        }
    }
    return kOpenTimeoutMs_default;
}

bool log_child_exit(ecuio_j2534_sur_handle_t* h, uint32_t* out_code)
{
    uint32_t code = 0;
    if (!child_exited(h, 0, &code)) {
        return false;
    }
    *out_code = code;
    const char* stage =
        (code == 1)   ? "bad argument count"
        : (code == 4) ? kLoadStage
        : (code == 5) ? "a mandatory export is missing (named in the child log)"
        : (code == 7) ? "could not connect to the app's pipe"
        : (code == ecuio_sur_client::kExitUnknown)
            ? "no status byte (the library may have ended it)"
            : "unknown";
    SUR_LOG(h, "open: child exited with code %lu (%s)\n",
            static_cast<unsigned long>(code), stage);
    return true;
}

ecuio_status_t child_exit_failed(uint32_t code)
{
    switch (code) {
    case 4:
        ecuio_detail_set("the surrogate couldn't load the DLL (the %s "
                         "is in its session log, in %s)",
                         kErrorWord, kLogPlace);
        return ECUIO_ERR_LOAD_FAILED;
    case 5:
        ecuio_detail_set("the DLL lacks a mandatory J2534 export (the "
                         "surrogate's session log, in %s, names it)",
                         kLogPlace);
        return ECUIO_ERR_LOAD_FAILED;
    case 7:
        ecuio_detail_set("the surrogate couldn't connect to the app's pipe");
        return ECUIO_ERR_SURROGATE_FAILED;
    case ecuio_sur_client::kExitUnknown:
        ecuio_detail_set("the surrogate ended while loading the library "
                         "without saying why (its session log, in %s, may "
                         "say more)",
                         kLogPlace);
        return ECUIO_ERR_LOAD_FAILED;
    default:
        ecuio_detail_set("the surrogate exited during startup with code %lu",
                         static_cast<unsigned long>(code));
        return ECUIO_ERR_SURROGATE_FAILED;
    }
}

} // namespace

namespace ecuio_sur_client {

ecuio_status_t spawn_failed(const char* stage, unsigned long err)
{
    if (err != 0) {
        ecuio_detail_set("couldn't start the surrogate: %s (%s %lu)", stage,
                         kErrorWord, err);
    } else {
        ecuio_detail_set("couldn't start the surrogate: %s", stage);
    }
    return ECUIO_ERR_SURROGATE_FAILED;
}

#ifdef _WIN32

ecuio_status_t spawn(ecuio_j2534_sur_handle_t* h, const char* dll_path,
                     uint32_t dll_arch)
{
    wchar_t wdll[ECUIO_J2534_DLL_PATH_LEN];
    if (!ecuio_utf8_to_wide(dll_path, wdll, _countof(wdll))) {
        ecuio_detail_set("the DLL path isn't valid UTF-8, or is too long");
        ecuio_j2534_sur_close(h);
        return ECUIO_ERR_LOAD_FAILED;
    }

    static volatile LONG counter = 0;
    const LONG seq = InterlockedIncrement(&counter);

    /* The log opens first, so every startup failure lands in it. Inheritable
     * only until the spawn: the child gets it as stdout/stderr, and the
     * client keeps its own copy for SUR_LOG. */
    SECURITY_ATTRIBUTES inherit_sa = { sizeof(inherit_sa), nullptr, TRUE };
    bool log_out_of_memory = false;
    h->log = ecuio_sur_log::open_session_log(
        seq, &inherit_sa, h->log_path, sizeof(h->log_path), &log_out_of_memory);
    if (log_out_of_memory) {
        ecuio_j2534_sur_close(h);
        return ECUIO_ERR_OUT_OF_MEMORY;
    }

    const SurrogateExe& sur = surrogate_for(dll_arch);
    wchar_t exe[MAX_PATH] = {};
    bool exe_from_env = false;
    char exe_why[160] = {};
    const bool exe_ok = resolve_exe_path(sur, exe, _countof(exe), &exe_from_env,
                                         exe_why, sizeof(exe_why));
    char exe8[3 * MAX_PATH];
    (void)ecuio_wide_to_utf8(exe, exe8, sizeof(exe8));
    if (!exe_ok) {
        SUR_LOG(h, "open: no surrogate exe: %s ('%s')\n", exe_why, exe8);
        ecuio_j2534_sur_close(h);
        ecuio_detail_set("no surrogate (%s): %s", sur.name8, exe_why);
        return ECUIO_ERR_SURROGATE_FAILED;
    }

    /* Unguessable, then local, user-only and first instance only
     * (ecuio_j2534_sur_create_pipe): no other process can sit on the
     * child's end. */
    char pipe_name[128];
    wchar_t wpipe[128];
    if (!make_pipe_name(seq, pipe_name, sizeof(pipe_name)) ||
        !ecuio_utf8_to_wide(pipe_name, wpipe, _countof(wpipe))) {
        const DWORD err = GetLastError();
        SUR_LOG(h, "open: pipe setup failed (err=%lu)\n", err);
        ecuio_j2534_sur_close(h);
        return spawn_failed("pipe setup", err);
    }
    void* pipe = nullptr;
    uint32_t pipe_err = 0;
    if (ecuio_j2534_sur_create_pipe(pipe_name, &pipe, &pipe_err) != ECUIO_OK) {
        const DWORD err = pipe_err;
        SUR_LOG(h, "open: CreateNamedPipe failed (err=%lu)\n", err);
        ecuio_j2534_sur_close(h);
        return spawn_failed("CreateNamedPipe", err);
    }
    h->pipe = static_cast<HANDLE>(pipe);
    h->io_event = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    if (h->io_event == nullptr) {
        const DWORD err = GetLastError();
        ecuio_j2534_sur_close(h);
        return spawn_failed("CreateEvent", err);
    }

    h->job = CreateJobObjectA(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION ji = {};
    ji.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (h->job == nullptr ||
        !SetInformationJobObject(h->job, JobObjectExtendedLimitInformation,
                                 &ji, sizeof(ji))) {
        const DWORD err = GetLastError();
        SUR_LOG(h, "open: job object setup failed (err=%lu)\n", err);
        ecuio_j2534_sur_close(h);
        return spawn_failed("job object setup", err);
    }

    wchar_t cmdline[MAX_PATH * 3 + 256];
    if (swprintf(cmdline, _countof(cmdline), L"\"%ls\" \"%ls\" \"%ls\"",
                 exe, wdll, wpipe) < 0) {
        ecuio_j2534_sur_close(h);
        return spawn_failed("the command line is too long", 0);
    }

    /* Only the log reaches the child: the handle list narrows inheritance,
     * which alone would pass every inheritable handle in the app. */
    STARTUPINFOEXW si = {};
    si.StartupInfo.cb = sizeof(si);
    alignas(void*) BYTE attr_buf[128];
    LPPROC_THREAD_ATTRIBUTE_LIST attrs = nullptr;
    if (h->log != INVALID_HANDLE_VALUE) {
        SIZE_T attr_size = 0;
        (void)InitializeProcThreadAttributeList(nullptr, 1, 0, &attr_size);
        attrs = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attr_buf);
        if (attr_size > sizeof(attr_buf) ||
            !InitializeProcThreadAttributeList(attrs, 1, 0, &attr_size)) {
            SUR_LOG(h, "open: attribute list failed (size %zu)\n",
                    static_cast<size_t>(attr_size));
            ecuio_j2534_sur_close(h);
            return spawn_failed("attribute list", 0);
        }
        if (!UpdateProcThreadAttribute(attrs, 0,
                                       PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                       static_cast<void*>(&h->log),
                                       sizeof(h->log), nullptr, nullptr)) {
            const DWORD err = GetLastError();
            DeleteProcThreadAttributeList(attrs);
            SUR_LOG(h, "open: handle list failed (err=%lu)\n", err);
            ecuio_j2534_sur_close(h);
            return spawn_failed("handle list", err);
        }
        si.lpAttributeList = attrs;
        si.StartupInfo.dwFlags |= STARTF_USESTDHANDLES;
        si.StartupInfo.hStdOutput = h->log;
        si.StartupInfo.hStdError  = h->log;
    }
    PROCESS_INFORMATION pi = {};
    /* The exe is named as application and in the command line, so
     * CreateProcess never searches for it. */
    const BOOL spawned = CreateProcessW(
        exe, cmdline, nullptr, nullptr, attrs != nullptr,
        CREATE_SUSPENDED | CREATE_NO_WINDOW |
            (attrs != nullptr ? EXTENDED_STARTUPINFO_PRESENT : 0),
        nullptr, nullptr, &si.StartupInfo, &pi);
    const DWORD spawn_err = GetLastError();
    if (attrs != nullptr) {
        DeleteProcThreadAttributeList(attrs);
    }
    if (!spawned) {
        SUR_LOG(h, "open: CreateProcess failed (err=%lu) exe='%s'\n", spawn_err, exe8);
        ecuio_j2534_sur_close(h);
        return spawn_failed("CreateProcess", spawn_err);
    }
    if (h->log != INVALID_HANDLE_VALUE) {
        /* No later spawn in the app inherits this session's log. */
        SetHandleInformation(h->log, HANDLE_FLAG_INHERIT, 0);
    }
    /* Logged while the child is suspended, so it heads the session log. */
    SUR_LOG(h, "open: child pid %lu, surrogate '%s'%s%s%s, dll '%s'\n",
            pi.dwProcessId, exe8, exe_from_env ? " (" : "",
            exe_from_env ? sur.env8 : "", exe_from_env ? ")" : "", dll_path);
    if (h->log_path[0] != '\0') {
        SUR_LOG(h, "open: log '%s'\n", h->log_path);
    }

    h->process = pi.hProcess;
    /* Kill-on-close is a guarantee: without the job a wedged child outlives
     * the app, so fail here. The child is still suspended, so terminating
     * it is clean. */
    if (!AssignProcessToJobObject(h->job, pi.hProcess)) {
        const DWORD err = GetLastError();
        SUR_LOG(h, "open: AssignProcessToJobObject failed (err=%lu)\n", err);
        TerminateProcess(pi.hProcess, 1);
        CloseHandle(pi.hThread);
        ecuio_j2534_sur_close(h);
        return spawn_failed("AssignProcessToJobObject", err);
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    /* A log ending here waited on the handshake; one ending above never
     * got this far. */
    const DWORD startup_ms = kStartupTimeoutMs;
    SUR_LOG(h, "open: child resumed, waiting up to %lu ms for its pipe\n",
            startup_ms);

    OVERLAPPED ov = {};
    ov.hEvent = h->io_event;
    BOOL conn = ConnectNamedPipe(h->pipe, &ov);
    DWORD cerr = GetLastError();
    bool connected = false;
    bool exited = false;
    uint32_t exit_code = 0;
    bool handshake_timed_out = false;
    if (conn || cerr == ERROR_PIPE_CONNECTED) {
        connected = true;
    } else if (cerr == ERROR_IO_PENDING) {
        const HANDLE waits[2] = { ov.hEvent, h->process };
        const DWORD wr = WaitForMultipleObjects(2, waits, FALSE, startup_ms);
        if (wr == WAIT_OBJECT_0) {
            DWORD xfer = 0;
            connected = GetOverlappedResult(h->pipe, &ov, &xfer, FALSE);
        } else if (wr == WAIT_OBJECT_0 + 1) {
            exited = log_child_exit(h, &exit_code);
        } else {
            handshake_timed_out = true;
            SUR_LOG(h,
                    "open: handshake timeout after %lu ms; child alive but "
                    "never opened the pipe (process startup stalled)\n",
                    startup_ms);
        }
    }

    /* A failed handshake can leave ConnectNamedPipe pending: cancel and drain
     * it before releasing the event and pipe, or the kernel completes it into
     * freed structures. CancelIoEx on a completed request just reports
     * NOT_FOUND. */
    if (!connected) {
        CancelIoEx(h->pipe, &ov);
        DWORD drained = 0;
        (void)GetOverlappedResult(h->pipe, &ov, &drained, TRUE);
    }
    if (!connected) {
        SUR_LOG(h, "open: handshake failed, child never connected\n");
        ecuio_j2534_sur_close(h);
        if (exited) {
            return child_exit_failed(exit_code);
        }
        if (handshake_timed_out) {
            ecuio_detail_set("the surrogate didn't start within %lu ms",
                             startup_ms);
            return ECUIO_ERR_SURROGATE_FAILED;
        }
        return spawn_failed("the pipe handshake", cerr);
    }

    h->pipe_connected = true;
    return ECUIO_OK;
}

bool has_child(const ecuio_j2534_sur_handle_t* h)
{
    return h->process != nullptr;
}

bool child_exited(ecuio_j2534_sur_handle_t* h, uint32_t wait_ms,
                  uint32_t* out_code)
{
    if (h->process == nullptr ||
        WaitForSingleObject(h->process, wait_ms) != WAIT_OBJECT_0) {
        return false;
    }
    DWORD code = 0;
    (void)GetExitCodeProcess(h->process, &code);
    *out_code = code;
    return true;
}

void child_kill(ecuio_j2534_sur_handle_t* h)
{
    if (h->process != nullptr) {
        TerminateProcess(h->process, 1);
    }
}

void release(ecuio_j2534_sur_handle_t* h)
{
    if (h->pipe != INVALID_HANDLE_VALUE) {
        CloseHandle(h->pipe);
    }
    if (h->io_event != nullptr) {
        CloseHandle(h->io_event);
    }
    if (h->process != nullptr) {
        CloseHandle(h->process);
    }
    if (h->job != nullptr) {
        CloseHandle(h->job);
    }
    if (h->log != INVALID_HANDLE_VALUE) {
        CloseHandle(h->log);
    }
}

#endif

}

extern "C" {

ecuio_status_t ecuio_j2534_sur_open(const char* dll_path, uint32_t dll_arch,
                                    ecuio_j2534_sur_handle_t** out_handle)
{
    if (dll_path == nullptr || out_handle == nullptr || dll_path[0] == '\0') {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *out_handle = nullptr;

    ecuio_j2534_sur_handle_t* h = new (std::nothrow) ecuio_j2534_sur_handle_t();
    if (h == nullptr) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
    const ecuio_status_t spawned =
        ecuio_sur_client::spawn(h, dll_path, dll_arch);
    if (spawned != ECUIO_OK) {
        return spawned;
    }

    ecuio_sur_request_t req = {};
    req.request_id = take_request_id(h);
    req.opcode = ECUIO_SUR_OP_OPEN;
    req.u.open.fingerprint = ECUIO_SUR_FINGERPRINT;
    ecuio_sur_response_t resp = {};
    const uint32_t open_ms = open_timeout_ms();
    if (!transact(h, req, &resp, open_ms)) {
        const bool timed_out = (h->pending_response_id == req.request_id);
        bool vendor_blocked = false;
        uint32_t code = 0;
        if (timed_out && !child_exited(h, 0, &code)) {
            SUR_LOG(h,
                    "open: no reply to OP_OPEN after %lu ms, child alive "
                    "(vendor blocked in DllMain or PassThruOpen)\n",
                    static_cast<unsigned long>(open_ms));
            vendor_blocked = true;
        } else {
            (void)child_exited(h, 1000, &code);
        }
        const bool exited = log_child_exit(h, &code);
        child_kill(h);
        uint32_t killed = 0;
        (void)child_exited(h, 1000, &killed);
        ecuio_j2534_sur_close(h);
        if (vendor_blocked) {
            ecuio_detail_set("PassThruOpen didn't return within %lu ms; the "
                             "driver may be waiting for its adapter",
                             static_cast<unsigned long>(open_ms));
            return ECUIO_ERR_VENDOR_REFUSED;
        }
        if (exited) {
            return child_exit_failed(code);
        }
        ecuio_detail_set("the surrogate stopped answering during PassThruOpen");
        return ECUIO_ERR_SURROGATE_FAILED;
    }
    /* Checked before the status: a child older than the check echoes nothing
     * and opens the device anyway; the close shuts that down. */
    if (resp.aux != ECUIO_SUR_FINGERPRINT) {
        SUR_LOG(h,
                "open: the surrogate was built from other shared headers "
                "(surrogate %08x, client %08x): %s\n",
                static_cast<unsigned>(resp.aux),
                static_cast<unsigned>(ECUIO_SUR_FINGERPRINT), kRebuild);
        ecuio_j2534_sur_close(h);
        ecuio_detail_set("the surrogate was built from other shared headers: "
                         "%s",
                         kRebuild);
        return ECUIO_ERR_SURROGATE_FAILED;
    }
    if (resp.status != static_cast<int32_t>(ECUIO_PT_STATUS_NOERROR)) {
        char text[ECUIO_PT_TEXT_LEN + 1];
        fetch_vendor_text(h, text);
        SUR_LOG(h, "open: PassThruOpen refused (vendor status %d)%s%s\n",
                resp.status, text[0] != '\0' ? ": " : "", text);
        ecuio_detail_set_vendor("PassThruOpen", resp.status, text);
        ecuio_j2534_sur_close(h);
        return ECUIO_ERR_VENDOR_REFUSED;
    }
    *out_handle = h;
    return ECUIO_OK;
}

} // extern "C"

#else

extern "C" {

ecuio_status_t ecuio_j2534_sur_open(const char*, uint32_t,
                                    ecuio_j2534_sur_handle_t**)
{ return ECUIO_ERR_NOT_IMPLEMENTED; }

} // extern "C"

#endif
