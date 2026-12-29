import ctypes
import subprocess
import sys
import tempfile
from ctypes import wintypes

sys.dont_write_bytecode = True
from cli_kit import give_consent, rows_of  # noqa: E402
from cli_write import PACED, SLOW, Case, ended, plan_images  # noqa: E402

WM_QUERYENDSESSION = 0x0011
user32 = ctypes.WinDLL("user32", use_last_error=True)
EACH = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
user32.EnumWindows.argtypes = [EACH, wintypes.LPARAM]
user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
user32.GetClassNameW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
user32.SendMessageTimeoutW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM,
                                       wintypes.LPARAM, wintypes.UINT, wintypes.UINT,
                                       ctypes.POINTER(ctypes.c_size_t)]


def hold_windows(pid):
    found = []

    @EACH
    def each(hwnd, _):
        name = ctypes.create_unicode_buffer(64)
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if (owner.value == pid and user32.GetClassNameW(hwnd, name, 64)
                and name.value == "EcuioEndHold"):
            found.append(hwnd)
        return True

    user32.EnumWindows(each, 0)
    return found


def ask(hwnd):
    answer = ctypes.c_size_t(99)
    if not user32.SendMessageTimeoutW(hwnd, WM_QUERYENDSESSION, 0, 0, 0, 5000,
                                      ctypes.byref(answer)):
        return None
    return answer.value


def asked_at(c, at, args, env):
    """Runs the flash, sends the session-end query once the phase is shown;
    returns the query's answer, the exit code, the write row, stderr and the
    windows left after the exit"""
    p = subprocess.Popen([c.cli] + args, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                         stdin=subprocess.DEVNULL, env=env)
    seen, answer = [], "the phase was never shown"
    for raw in p.stdout:
        seen.append(raw)
        if f'"type":"phase","phase":"{at}"'.encode() in raw:
            windows = hold_windows(p.pid)
            answer = ask(windows[0]) if len(windows) == 1 else f"{len(windows)} windows"
            break
    rest, err = p.communicate(timeout=600)
    w = ended(rows_of((b"".join(seen) + rest).decode()))
    return answer, p.returncode, w, err.decode(errors="replace"), hold_windows(p.pid)


def before_case(c):
    flash = c.args("flash", ["--image", c.image, "--own-restore"])
    answer, code, w, err, left = asked_at(c, "unlocking", flash, c.env(env_extra=SLOW))
    if (answer, code, w.get("end"), w.get("recovery"), left) != (1, 4, "canceled", "none", []) \
            or "past the point of no return" in err:
        return f"before the first erase: answer {answer} exit {code} {w!r} {left} {err!r}"
    return None


def past_case(c):
    flash = c.args("flash", ["--image", c.image, "--own-restore"])
    answer, code, w, err, left = asked_at(c, "writing", flash, c.env(env_extra=SLOW))
    if (answer, code, w.get("end"), w.get("recovery"), left) != (0, 0, "written", "none", []) \
            or "past the point of no return: the write runs to its end" not in err:
        return f"past the first erase: answer {answer} exit {code} {w!r} {left} {err!r}"
    return None


def question_case(c):
    give_consent(c.cli, c.kernel_close, c.store())
    own = ["--image", plan_images(c, c.kernel_close, "flash-code")[-1], "--own-restore"]
    env = c.env("helper,bare", {"ECUIO_FAKE_KERNEL": "1", "ECUIO_FAKE_KEY_OFF_MS": "3000",
                                "ECUIO_FAKE_RESET_SILENT_MS": "150", **PACED,
                                "ECUIO_FAKE_SLOW_UNTIL": "3602:2"})
    answer, code, w, err, left = asked_at(
        c, "ignition_off", c.args("flash", own, plugin=c.kernel_close), env)
    if (answer, code, w.get("end"), w.get("recovery"), left) != (1, 0, "written", "none", []):
        return f"at the ignition-off question: answer {answer} exit {code} {w!r} {err!r}"
    return None


def main(argv):
    if len(argv) != 4:
        print("usage: cli_end_hold.py <havne-cli> <cli_write_fixture> <fake_j2534.dll>")
        return 2
    failed = 0
    for case in (before_case, past_case, question_case):
        with tempfile.TemporaryDirectory(prefix="havne-cli-end-hold-") as d:
            why = case(Case(argv[1], argv[2], argv[3], d))
        print(("FAIL  " + why) if why else f"ok    {case.__name__}")
        failed += 1 if why else 0
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
