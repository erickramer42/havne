import argparse
import re
import sys

LINE = re.compile(r"\((\d+\.\d+)\)\s+\S+\s+([0-9A-Fa-f]{3})#([0-9A-Fa-f]*)")
FUNCTIONAL = 0x7DF
KEEP_GAP_S = 5.0
POLL_S = 0.5
POLL_SLACK_S = 0.05
ANSWER_S = 0.15
GONE_FROM_S = 1.5
GONE_POLLS = 2
RETURN_S = 2.5
CODES_MASK = 0xAF


def frames_of(lines):
    out = []
    for line in lines:
        m = LINE.search(line)
        if m:
            out.append((float(m.group(1)), int(m.group(2), 16), bytes.fromhex(m.group(3))))
    return out


def messages_of(frames):
    out, open_ = [], {}
    for t, can_id, data in frames:
        if not data:
            continue
        kind = data[0] >> 4
        if kind == 0:
            out.append((t, can_id, data[1:1 + (data[0] & 0x0F)]))
        elif kind == 1 and len(data) >= 2:
            size = ((data[0] & 0x0F) << 8) | data[1]
            open_[can_id] = (t, size, bytearray(data[2:]))
        elif kind == 2 and can_id in open_:
            start, size, got = open_[can_id]
            got += data[1:]
            if len(got) >= size:
                out.append((start, can_id, bytes(got[:size])))
                del open_[can_id]
    return out


def beside_back(msgs, rx, routine_at, back, before):
    late = []
    for can_id in sorted(set(before) - {rx}):
        woke = [m[0] for m in msgs if m[1] == can_id - 8 and m[2] == b"\x10\x01" and m[0] > routine_at]
        answers = [m[0] for m in msgs if m[1] == can_id and m[2][:2] == b"\x50\x01"]
        back_at = [r for w in woke if w >= back for r in answers if w < r <= w + ANSWER_S]
        if any(w < back for w in woke):
            late.append("%X woken before the restart" % can_id)
        elif not back_at or back_at[0] - back > RETURN_S:
            late.append("%X not back within %.1f s" % (can_id, RETURN_S))
    return not late, "; ".join(late) if late else "every module beside back within %.1f s" % RETURN_S


def judge(lines, rx, closing=None):
    tx = rx - 8
    want = b"\x31\x01" + (closing or b"")
    msgs = messages_of(frames_of(lines))
    results = []

    def result(name, ok, detail):
        results.append((name, ok, detail))

    sent = [m for m in msgs if m[1] == tx and (m[2] == want if closing else m[2][:2] == want)]
    if not sent:
        result("routine", False, "no %s to %X" % (want.hex(" ").upper(), tx))
        return results
    routine = sent[-1]
    answer = next((m for m in msgs if m[1] == rx and m[0] >= routine[0] and m[2][:2] == b"\x71\x01"), None)
    result("routine", answer is not None,
           "31 01 %s at %.3f, answered %s" % (routine[2][2:4].hex().upper(), routine[0],
                                              "at %.3f" % answer[0] if answer else "never"))
    keeps = [m[0] for m in msgs if m[1] == FUNCTIONAL and m[2] == b"\x3e\x80" and m[0] <= routine[0]]
    gap = routine[0] - keeps[-1] if keeps else None
    result("keep-alive", gap is None or gap >= KEEP_GAP_S,
           "none before the routine" if gap is None else "last 3E 80 %.3f s before the routine" % gap)
    if answer is None:
        return results
    polls = [m[0] for m in msgs if m[1] == tx and m[2] == b"\x10\x01" and m[0] > answer[0]]
    early = [p for p in polls if p - answer[0] < POLL_S - POLL_SLACK_S]
    gaps = [b - a for a, b in zip(polls, polls[1:])]
    short = [g for g in gaps if g < POLL_S - POLL_SLACK_S]
    result("poll", bool(polls) and not early and not short,
           "%d polls, first %s after the answer, %d closer than %.2f s"
           % (len(polls), "%.3f s" % (polls[0] - answer[0]) if polls else "none", len(short), POLL_S))
    replies = [m[0] for m in msgs if m[1] == rx]

    def answered(at):
        return any(at < r <= at + ANSWER_S for r in replies)

    run, most, back, seen, heard = 0, 0, None, 0, 0
    for p in polls:
        if p - answer[0] < GONE_FROM_S:
            continue
        seen += 1
        got = answered(p)
        heard += got
        if not got:
            run += 1
            most = max(most, run)
        elif run >= GONE_POLLS:
            back = p
            break
        else:
            run = 0
    result("restart", back is not None,
           "%X back at %.3f after %d unanswered polls" % (rx, back, most) if back is not None
           else "%X answered %d of %d polls: it didn't restart" % (rx, heard, seen)
           if most < GONE_POLLS
           else "%X never came back (%d unanswered polls)" % (rx, most))
    before, after = {}, {}
    for t, can_id, data in msgs:
        if data[:2] == b"\x59\x02":
            (before if t < routine[0] else after)[can_id] = data
    if back is not None:
        result("beside", *beside_back(msgs, rx, routine[0], back, before))
    for can_id in sorted(before):
        data = after.get(can_id)
        codes = [] if data is None else [data[i:i + 3].hex().upper() for i in range(3, len(data) - 3, 4)
                                         if data[i + 3] & CODES_MASK]
        result("codes %X" % can_id, data is not None and not codes,
               "not read after the run" if data is None else ("no codes" if not codes else " ".join(codes)))
    rpm = [((d[2] << 8) | d[3]) / 4 for t, i, d in msgs
           if d[:2] == b"\x41\x0c" and len(d) >= 4 and t > routine[0]]
    result("engine", not any(r > 0 for r in rpm),
           "no rpm read" if not rpm else "highest rpm %.0f" % max(rpm))
    return results


def report(results):
    for name, ok, detail in results:
        print("%s  %s  %s" % ("pass" if ok else "FAIL", name, detail))
    return 0 if results and all(ok for _, ok, _ in results) else 1


def frame(t, can_id, payload):
    return "(%.6f) can0 %03X#%s" % (t, can_id, payload)


def sf(t, can_id, data):
    return frame(t, can_id, ("%02X" % len(data)) + data.hex().upper())


def capture(keep_s=6.0, first_poll_s=0.5, gone=(2.0, 8.0), codes=b"", rpm=0, kernel=False, beside_s=0.1):
    lines = [sf(0.0, 0x7E0, b"\x19\x02\xaf"), sf(0.01, 0x7E8, b"\x59\x02\xff"),
             sf(0.02, 0x600, b"\x19\x02\xaf"), sf(0.03, 0x608, b"\x59\x02\xff")]
    if kernel:
        lines += [sf(1.0, 0x7E0, b"\x31\x01\x03\x01"), sf(1.004, 0x7E8, b"\x71\x01\x03\x01"),
                  sf(1.2, 0x7E0, b"\x10\x01"), sf(1.204, 0x7E8, b"\x50\x01\x00\x32\x01\xf4"),
                  sf(1.5, FUNCTIONAL, b"\x3e\x80")]
    lines += [sf(10.0 - keep_s, FUNCTIONAL, b"\x3e\x80"),
             sf(10.0, 0x7E0, b"\x31\x01\x02\x00"), sf(10.004, 0x7E8, b"\x71\x01\x02\x00")]
    t = 10.004 + first_poll_s
    while t < 20.0:
        lines.append(sf(t, 0x7E0, b"\x10\x01"))
        if not gone[0] <= t - 10.0 < gone[1]:
            lines.append(sf(t + 0.004, 0x7E8, b"\x50\x01\x00\x32\x01\xf4"))
        t += 0.5
    if beside_s is not None:
        woke = 10.0 + gone[1] + beside_s
        lines += [sf(woke, 0x600, b"\x10\x01"), sf(woke + 0.004, 0x608, b"\x50\x01\x00\x32\x01\xf4")]
    after =b"\x59\x02\xff" + codes
    lines += [sf(21.0, 0x7E0, b"\x19\x02\xaf"), sf(21.01, 0x7E8, b"\x59\x02\xff"),
              sf(21.02, 0x600, b"\x19\x02\xaf")]
    if len(after) <= 7:
        lines.append(sf(21.03, 0x608, after))
    else:
        lines.append(frame(21.03, 0x608, "1%03X" % len(after) + after[:6].hex().upper()))
        rest, n = after[6:], 1
        while rest:
            lines.append(frame(21.04 + n / 100, 0x608, "%02X" % (0x20 | n) + rest[:7].hex().upper()))
            rest, n = rest[7:], n + 1
    if rpm:
        lines.append(sf(22.0, 0x7E8, bytes([0x41, 0x0C, (rpm * 4) >> 8, (rpm * 4) & 0xFF])))
    return lines


def selftest():
    def failed(lines, closing=None):
        return sorted(name for name, ok, _ in judge(lines, 0x7E8, closing) if not ok)

    cases = [
        ("a clean close", capture(), []),
        ("the keep-alive up to the routine", capture(keep_s=0.001), ["keep-alive"]),
        ("a poll at once", capture(first_poll_s=0.01), ["poll"]),
        ("a module that never restarts", capture(gone=(0, 0)), ["restart"]),
        ("a module that never came back", capture(gone=(2.0, 99.0)), ["restart"]),
        ("one poll unanswered, then answered again", capture(gone=(2.0, 2.5)), ["restart"]),
        ("a code left", capture(codes=b"\xc4\x01\x00\x09"), ["codes 608"]),
        ("two codes left", capture(codes=b"\xc4\x01\x00\x09\xc1\x00\x00\x09"), ["codes 608"]),
        ("a record no status bit of core's mask marks", capture(codes=b"\xc4\x01\x00\x50"), []),
        ("an engine start", capture(rpm=700), ["engine"]),
        ("a module beside left to S3", capture(beside_s=None), ["beside"]),
        ("a module beside back 3 s after the restart", capture(beside_s=3.0), ["beside"]),
        ("a module beside woken during the restart", capture(beside_s=-3.0), ["beside"]),
        ("a kernel's start routine ahead of the closing one", capture(kernel=True), []),
        ("a kernel read's keep-alive up to the closing routine",
         capture(kernel=True, keep_s=0.001), ["keep-alive"]),
        ("a kernel read's code left", capture(kernel=True, codes=b"\xc4\x01\x00\x09"), ["codes 608"]),
    ]
    bad = 0
    for name, lines, want in cases:
        got = failed(lines)
        if got != want:
            bad += 1
            print("selftest: %s: failed %s, want %s" % (name, got, want))
    detail = dict((n, d) for n, _, d in judge(capture(codes=b"\xc4\x01\x00\x09"), 0x7E8))
    if detail.get("codes 608") != "C40100":
        bad += 1
        print("selftest: the code's words: %r" % detail.get("codes 608"))
    one = dict((n, d) for n, _, d in judge(capture(gone=(2.0, 2.5)), 0x7E8))
    if not one["restart"].startswith("7E8 answered 16 of 17 polls: it didn't restart"):
        bad += 1
        print("selftest: one poll unanswered: %r" % one["restart"])
    if judge(["no frames"], 0x7E8) != [("routine", False, "no 31 01 to 7E0")]:
        bad += 1
        print("selftest: an empty capture")
    named = dict((n, d) for n, _, d in judge(capture(kernel=True), 0x7E8, b"\x02\x00"))
    if failed(capture(kernel=True), b"\x02\x00") or not named["routine"].startswith("31 01 0200 at 10.000"):
        bad += 1
        print("selftest: the closing routine named: %r" % named.get("routine"))
    if judge(capture(kernel=True), 0x7E8, b"\x03\x04") != [("routine", False, "no 31 01 03 04 to 7E0")]:
        bad += 1
        print("selftest: a closing routine never sent")
    print("selftest: %d of %d failed" % (bad, len(cases) + 5))
    return 1 if bad else 0


def main(argv):
    p = argparse.ArgumentParser(
        description="Judge a candump log of a closing routine's close against the pass list. "
                    "The closing routine is the last 31 01 sent to the run's module (a kernel "
                    "read starts its kernel with an earlier one), or the last one with "
                    "--routine's two bytes. The list: the last functional 3E 80 at least 5 s "
                    "before that routine, one 10 01 every "
                    "0.5 s and none within 0.5 s of the routine's answer, the module unanswered "
                    "for polls from about 2 s after the routine and then back, every other "
                    "module read before the run answering a 10 01 within 2.5 s of that return "
                    "and asked none before it, no code after "
                    "the run on any module whose codes were read before it, no engine start.")
    sub = p.add_subparsers(dest="command", required=True)
    check = sub.add_parser("check", help="judge a candump -L log; exit 1 on any FAIL")
    check.add_argument("log")
    check.add_argument("--rx", default="7E8", help="the run's module's reply ID (hex)")
    check.add_argument("--routine", help="the plan's closing routine, two bytes (hex, as 0304)")
    sub.add_parser("selftest")
    args = p.parse_args(argv)
    if args.command == "selftest":
        return selftest()
    closing = bytes.fromhex(args.routine) if args.routine else None
    if closing is not None and len(closing) != 2:
        p.error("--routine is two bytes")
    with open(args.log, encoding="utf-8", errors="replace") as f:
        return report(judge(f, int(args.rx, 16), closing))


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
