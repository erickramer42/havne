# J2534 backend decisions

The one J2534 backend, the Linux library loader and the Windows surrogate's token. The loader routing, the shared
types, the relay and the surrogate's threading are in [j2534.md](j2534.md).

## ADR-0025: One J2534 backend, every vendor DLL runs in a surrogate process

**Status:** Accepted. Replaces the routing of ADR-0009; builds on ADR-0008 and ADR-0014.

**Context:** An in-proc backend and a surrogate backend each implemented the same J2534 semantics, and their
divergence was a recurring bug class. Only the surrogate has met hardware; in-proc wrote no session log, and a
vendor DLL crashing there took the app and its open recording with it.

**Decision:**
- Every vendor DLL loads in a surrogate of its own architecture. `ecuio_j2534_open` sniffs the PE machine type:
  x86 goes to `ecuio-j2534-surrogate.exe`; x64, and a PE for any other machine (ARM64, IA64, ...), goes to
  `ecuio-j2534-surrogate-x64.exe`, built in the app's own tree and shipped beside it, which loads or refuses
  the file as the app's own process would (an ARM64 DLL fails with Windows error 193). Nothing loads in the
  app's process.
- A file the sniff cannot open, or that is not a PE, is refused with `ECUIO_ERR_LOAD_FAILED` before any spawn,
  with a detail that says why ("couldn't open the DLL (Windows error 2)", "the file isn't a Windows DLL",
  ADR-0018).
- `dll_arch` and discovery's architecture keep their values: anything but x86 and x64 is
  `ECUIO_DLL_ARCH_UNKNOWN`.
- No fallback: a missing surrogate exe is `ECUIO_ERR_SURROGATE_FAILED` with a detail naming the exe, never a
  quiet in-proc load.
- `j2534_loader.cpp` keeps discovery, the path rule, the sniff and the handle; each vendor-call helper forwards
  to the client (`ecuio_j2534_sur_*`). The child is the one place a vendor function is called, so a change to
  J2534 semantics lands once. No in-proc mode for tests either: it would keep the second implementation alive.
- `ecuio_session_info_t.backend` is always `ECUIO_BACKEND_J2534_SURROGATE` for a J2534 session.
  `ECUIO_BACKEND_J2534_INPROC` stays defined (append-only values) and is reported by no session; the bridge
  names a session reporting it as an unknown backend. The activity log reads "Session: x64 DLL, through the
  surrogate".
- Both exes sit next to the running exe. `ECUIO_SURROGATE_EXE` relocates the x86 one and
  `ECUIO_SURROGATE_X64_EXE` the x64 one: two variables because a cross-arch run sets the x86 one while other
  cases load the x64 fake. Each takes an absolute path to an existing file of that exe's name and is always
  logged.
- `packaging/windows/stage.ps1` fails the release when either exe is missing beside the app's executable and
  checks both for a C runtime import (each links it statically, `/MT`).
- Tests reach the fake only through its control page (`tests/fakes/fake_control.h`), because hooks resolved from the
  fake in the test's own process cannot see the child's instance. The page carries knobs, the inbox, the write
  count, the first 16 recorded writes (bytes and flags), the last connect's parameters, the last filter started
  and stopped, filter gating, the opener's PID and the disconnect and close counts. Its layout is pinned: fixed
  width fields, a `static_assert` on `sizeof(Page)` compiled into the x86 and x64 fake, and a layout version
  beside `kMagic` raised with any change; the fake ignores a page whose version is not its own, and a test that
  sees `opener_pid` unset fails at once (the page is outside the surrogate's fingerprint handshake).
- The bridge's `AsyncConnectOpensOffGuiThread` is pinned by timing (the connect returns while a stalled open
  holds the child) and `connecting`, since under the surrogate `PassThruOpen` always runs on the child's only
  thread.
- The fake knob `ECUIO_FAKE_EXIT_ON_READ` ends the child's process during a read: the session reports a hard
  failure, the test process lives and a new session connects.
- Every J2534 session writes the surrogate's session log (every vendor call and status; each frame with
  `ECUIO_SUR_LOG_FRAMES=1`). A crashing x64 vendor DLL ends its child, not the app. Debugging a vendor DLL means
  attaching to the child.
- Pointer-bearing ioctls (`FAST_INIT`, `FIVE_BAUD_INIT`) stay out of reach; K-line support would need wire forms
  in the relay (ADR-0011).
- CI's x64 Windows job runs the J2534 suite through the x64 child, and its `win-cross` job through the x86 one.

**Why:** One implementation of the vendor calls, the one the VX has run, with a session log and crash
isolation. The cost is a process per session (the exe's cold start on the first connect; each read is a pipe
round trip, negligible at the read cap) and a missing x64 surrogate failing the session. Refused: keeping both
backends with parity tests (every change still written twice, x64 unproven, no log or isolation); one shared
vendor-call layer compiled into both hosts (keeps two hosts for a direct-call speed nothing needs); refusing x64
DLLs (the x64 surrogate already builds and runs in CI, so supporting it costs one copy and one check).

## ADR-0070: J2534 on Linux loads a library named by path in a child process

**Status:** Accepted. Extends ADR-0025 to Linux; ADR-0008, ADR-0011 and ADR-0014 hold for the child.

**Context:** Open-source J2534 drivers exist for Linux, each serving its own device (the OpenPort 2.0 driver
at github.com/NikolaKozina/j2534, BSD-3, over libusb). Linux has no registry of installed drivers. A driver
runs vendor code that can crash or hang: the OBDX Pro VX's `PassThruOpen` hangs with no adapter attached.

**Decision:**
- `j2534:///path/to/libj2534.so` names the library by its absolute path; an empty or relative selector, or a
  vendor name, is `ECUIO_ERR_BAD_URI` ("name the J2534 library by its absolute path"). Discovery stays
  Windows-only (`ECUIO_ERR_NOT_IMPLEMENTED`). The query keys are Windows'.
- The library loads in a child, `ecuio-j2534-surrogate` beside the app, the core library or at
  `ECUIO_SURROGATE_EXE`, never in the app: a crash or hang ends or wedges the child, the app reports a hard
  failure and a close kills it. The child is the Windows surrogate's request loop, compiled for Linux: one
  thread, the same opcodes, wire structs, fingerprint, ioctl whitelist and exit codes, `dlopen` (RTLD_NOW)
  and `dlsym` in place of `LoadLibraryExW` and `GetProcAddress`. The core's transport, worker and client are
  the Windows code; only the spawn, the pipe's bytes and the child's life differ by host.
- The pipe is a `socketpair`, the child's end its descriptor 3, and a status pipe's write end its descriptor 4;
  every other descriptor closes before `exec`.
  A keeper thread forks the child and waits for it; the child's `PR_SET_PDEATHSIG` (SIGKILL) follows that
  thread, so a close or the app's death kills it, as the Windows job object does. The child is cloned with its pidfd
  (Linux 5.4 or newer; an older kernel fails the open), and the keeper waits and kills through it: a host that
  reaps the child itself (SIGCHLD ignored, `waitpid(-1)`) leaves no PID for a kill to reach. The keeper reaps
  only under the handle's lock, the one a kill by PID holds. The child writes its exit code to its descriptor
  4 before it returns, so a host that reaps it still learns a load failure; a child ended by a signal then
  leaves the code unknown, and a close rests on its answer to `OP_SHUTDOWN`. A child ended by a signal
  reports `128 +` the signal (a kill is 137).
- The session log is `$TMPDIR/ecuio-surrogate-<pid>-<n>.log` (`/tmp` without `TMPDIR`), mode 0600, created
  new; the newest 50 are kept. There is no fixed name to rotate.
- The child calls a vendor's function through a pointer returning `int32_t`: the open-source driver declares
  `int32_t` returns and `unsigned long` fields, so `PASSTHRU_MSG` and `SCONFIG` keep `j2534_ptypes.h`'s
  `unsigned long` (8 bytes on LP64, as the driver compiles them). `?baud=` and `?flags=` are held to 32 bits,
  the wire's width, on every platform.
- The fake vendor library builds as `fake_j2534.so` from the fake DLL's sources (`tests/win32_shim.h` stands
  in for the Win32 calls; the control page is POSIX shared memory). CI's Linux job runs the J2534 suites
  (`test_j2534_surrogate`, `test_j2534_stream`, `test_j2534_health`) through the Linux child.

**Why:** One code path for core and transport, and the isolation ADR-0025 gives Windows: a library hanging in
`PassThruOpen` costs the open's window, not the app. Refused: `dlopen` in the app (a hang or crash takes the
app and its recording); a separate Linux backend (two implementations of the vendor calls again); discovery
from a configuration file (no standard location exists, and a path is what each driver documents). No adapter
has run on Linux yet: the proof is the fake library; a driver's device is a bench step.

## ADR-0091: The Windows surrogate runs under a restricted token; low integrity is opt-in

**Status:** Proposed (draft, 2026-12-24); nothing of it is built. Built, it amends ADR-0008's spawn.

**Context:** A vendor DLL has the user's rights, an administrator's under an elevated app. The VX's driver (read,
not run) is a .NET Framework 4.8 assembly that opens a COM port read-write, uses WMI and writes its own files.

| Option | Blocks | Breaks for that driver |
|---|---|---|
| Restricted token, medium integrity | Privileges and the Administrators group; not the user's files or the network | Nothing expected |
| Low integrity | Also writes to anything unlabeled (the profile, HKCU, other processes); not reads or the network | The port (a device carries no label, so a low writer is refused), its configuration and logs; WMI unmeasured |
| AppContainer | Everything not granted to the container: files, registry, network, devices, named objects | The port, WMI, its files; the runtime's start is undocumented |

**Decision:**
- A spawn runs at `restricted` (the default), `low` or `off`, named by `ECUIO_SURROGATE_SANDBOX`: read at
  spawn, always logged, an unknown value failing the open. The session log's spawn line names the level.
- `restricted`: a `CreateRestrictedToken` copy of the app's token (`DISABLE_MAX_PRIVILEGE`, Administrators
  deny-only, medium integrity at most) through `CreateProcessAsUserW`; the job allows one process and the UI
  limits a message box survives. No dynamic-code, win32k or signature policy: each stops the driver.
- `low`: `restricted` at low integrity, with a low label on the pipe. It becomes the default only after a
  bench run holds a VX session under it. `off`: ADR-0008's spawn.
- The fallback is the user's: a driver that fails under a level fails the open, its detail naming the level.
  The client never retries lower, since a denied port looks like an absent adapter.
- Tests: a probe knob on the fake DLL reads its token and tries a file, an HKCU value, a child process and a
  named event at `PassThruOpen`; a case per level pins each result, and every J2534 suite runs at the default.

**Why:** It is a floor, not containment, but a default no driver runs under would be turned off by everyone.
Refused: an AppContainer, a restricting SID list, low by default, a query key (a DLL's address could free it).
