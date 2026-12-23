import argparse
import re
import sys

LINE = re.compile(r"\((\d+\.\d+)\)\s+\S+\s+([0-9A-Fa-f]{3})#([0-9A-Fa-f]*)")
ANSWER_S = 0.15
RETURN_S = 2.5
CODES_MASK = 0xAF
FUNCTIONAL = 0x7DF
KEY_OFF_POLLS = 3


def polled_replies(msgs, rx):
    return [m[0] for m in msgs if m[1] == rx and (m[2][:2] == b"\x50\x01" or m[2][:2] == b"\x7f\x10")]


def frames_of(lines):
    out = []
    for line in lines:
        m = LINE.search(line)
        if m:
            out.append((float(m.group(1)), int(m.group(2), 16), bytes.fromhex(m.group(3))))
    return out


def since_lines(lines, since):
    if since is None:
        return list(lines)
    return [x for x in lines if (m := LINE.search(x)) and float(m.group(1)) >= since]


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


def beside_back(msgs, rx, reset_at, back, before):
    late = []
    for can_id in sorted(set(before) - {rx}):
        woke = [m[0] for m in msgs if m[1] == can_id - 8 and m[2] == b"\x10\x01" and m[0] > reset_at]
        answers = [m[0] for m in msgs if m[1] == can_id and m[2][:2] == b"\x50\x01"]
        back_at = [r for w in woke if w >= back for r in answers if w < r <= w + ANSWER_S]
        if any(w < back for w in woke):
            late.append("%X woken before the restart" % can_id)
        elif not back_at or back_at[0] - back > RETURN_S:
            late.append("%X not back within %.1f s" % (can_id, RETURN_S))
    return not late, "; ".join(late) if late else "every module beside back within %.1f s" % RETURN_S


def freed(msgs, rx, back):
    free = [m[0] for m in msgs if m[1] == FUNCTIONAL and m[2] == b"\x10\x81" and m[0] >= back]
    first = min([m[0] for m in msgs if m[1] != rx - 8 and m[1] != FUNCTIONAL and m[2] == b"\x10\x01"
                 and m[0] >= back] + [float("inf")])
    if not free or free[0] - back > RETURN_S:
        return False, "no functional 10 81 within %.1f s of the restart" % RETURN_S
    if free[0] > first:
        return False, "the functional 10 81 after a module beside's 10 01"
    return True, "functional 10 81 %.3f s after the restart" % (free[0] - back)


def judge(lines, rx, since=None):
    tx = rx - 8
    msgs = messages_of(frames_of(lines))
    results = []

    def result(name, ok, detail):
        results.append((name, ok, detail))

    sent = [m for m in msgs if m[1] == tx and m[2] == b"\x11\x01"]
    if not sent:
        result("reset", False, "no 11 01 to %X" % tx)
        return results
    reset = sent[-1]
    answer = next((m for m in msgs if m[1] == rx and m[0] >= reset[0] and m[2][:2] == b"\x51\x01"), None)
    result("reset", answer is not None,
           "11 01 at %.3f, answered %s" % (reset[0], "at %.3f" % answer[0] if answer else "never"))
    if answer is None:
        return results
    polls = [m[0] for m in msgs if m[1] == tx and m[2] == b"\x10\x01" and m[0] > answer[0]]
    replies = polled_replies(msgs, rx)

    def answered(at, until):
        return any(at < r <= min(at + ANSWER_S, until) for r in replies)

    missed, back = 0, None
    for p, until in zip(polls, polls[1:] + [float("inf")]):
        if answered(p, until):
            back = p
            break
        missed += 1
    result("restart", back is not None and missed > 0,
           "%X back at %.3f after %d unanswered polls" % (rx, back, missed) if back is not None and missed
           else "%X answered its first poll: it didn't restart" % rx if back is not None
           else "%X never came back (%d unanswered polls)" % (rx, missed))
    before, after = {}, {}
    for t, can_id, data in msgs:
        if data[:2] == b"\x59\x02":
            (before if t < reset[0] else after)[can_id] = data
    if since is not None and not before:
        result("since", False, "no 59 02 read between %.3f and the 11 01: start --since before the run" % since)
    if back is not None:
        result("beside", *beside_back(msgs, rx, reset[0], back, before))
        if any(m[1] == FUNCTIONAL and m[2] == b"\x10\x82" for m in msgs if m[0] < reset[0]):
            result("free", *freed(msgs, rx, back))
    for can_id in sorted(before):
        data = after.get(can_id)
        codes = [] if data is None else [data[i:i + 3].hex().upper() for i in range(3, len(data) - 3, 4)
                                         if data[i + 3] & CODES_MASK]
        result("codes %X" % can_id, data is not None and not codes,
               "not read after the run" if data is None else ("no codes" if not codes else " ".join(codes)))
    rpm = [((d[2] << 8) | d[3]) / 4 for t, i, d in msgs
           if d[:2] == b"\x41\x0c" and len(d) >= 4 and t > reset[0]]
    result("engine", not any(r > 0 for r in rpm),
           "no rpm read" if not rpm else "highest rpm %.0f" % max(rpm))
    return results


def judge_off(lines, rx, since=None):
    tx = rx - 8
    msgs = messages_of(frames_of(lines))
    results = []
    replies = polled_replies(msgs, rx)
    heard, silent, off = False, 0, None
    polls = [m[0] for m in msgs if m[1] == tx and m[2] == b"\x10\x01"]
    first = polls[0] if polls else float("inf")
    if since is not None and not any(m[1] == rx and m[2][:2] == b"\x59\x02" and m[0] < first for m in msgs):
        results.append(("since", False, "no 59 02 read between %.3f and the first 10 01: start --since before the run"
                        % since))
    for p, until in zip(polls, polls[1:] + [float("inf")]):
        if any(p < r <= min(p + ANSWER_S, until) for r in replies):
            heard, silent = True, 0
        elif heard:
            silent += 1
            if silent == KEY_OFF_POLLS and off is None:
                off = p
    clear = next((m[0] for m in msgs if m[1] in (tx, FUNCTIONAL) and m[2][:1] == b"\x14"), None)
    if off is not None:
        why = "%X silent for %d polls in a row at %.3f after an answer" % (rx, KEY_OFF_POLLS, off)
    elif not heard:
        why = "%X never answered a 10 01: not judged off" % rx
    else:
        why = "%X answered, then fewer than %d unanswered polls in a row" % (rx, KEY_OFF_POLLS)
    results.append(("key off", off is not None, why))
    if clear is None:
        results.append(("clear", off is None, "no clear sent" if off is None else "no clear after the key-off"))
    elif not heard:
        results.append(("clear", False, "a clear at %.3f with no answer heard" % clear))
    else:
        after = off is not None and clear > off
        results.append(("clear", after, "clear at %.3f, %s" % (
            clear, "after the key-off at %.3f" % off if after else "before the key-off")))
    results += clears_judged(msgs)
    restart = next((m[0] for m in msgs if m[1] == tx and m[2] == b"\x11\x01"), None)
    results.append(("no restart", restart is None,
                    "no 11 01 sent" if restart is None else "11 01 sent at %.3f" % restart))
    return results


def clears_judged(msgs):
    results = []
    sent = {}
    for t, can_id, data in msgs:
        if can_id != FUNCTIONAL and data[:1] == b"\x14" and 0x700 <= can_id < 0x7F0:
            sent.setdefault(can_id, []).append(t)
    for tx in sorted(sent):
        times = sent[tx]
        replies = sorted((m[0], m[2]) for m in msgs if m[1] == tx + 8 and m[0] > times[0]
                         and (m[2][:1] == b"\x54" or m[2][:2] == b"\x7f\x14"))
        pending = [r for r in replies if r[1] == b"\x7f\x14\x78"]
        final = [r for r in replies if r[1] != b"\x7f\x14\x78"]
        if len(times) > 1:
            ok, why = False, "%d 14 sent, one is the rule (a refusal is final)" % len(times)
        elif pending and not final:
            ok, why = False, "78 at %.3f never followed to a final answer" % pending[-1][0]
        elif final:
            ok, why = True, "answered %s at %.3f" % (final[0][1].hex().upper(), final[0][0])
        else:
            ok, why = True, "14 unanswered (module off)"
        results.append(("14 %X" % tx, ok, why))
    return results


def report(results):
    for name, ok, detail in results:
        print("%s  %s  %s" % ("pass" if ok else "FAIL", name, detail))
    return 0 if results and all(ok for _, ok, _ in results) else 1


def frame(t, can_id, payload):
    return "(%.6f) can0 %03X#%s" % (t, can_id, payload)


def sf(t, can_id, data):
    return frame(t, can_id, ("%02X" % len(data)) + data.hex().upper())


def capture(gone=(0.0, 8.0), codes=b"", rpm=0, beside_s=0.1, every=0.15, burst=False, free_s=None):
    lines = [sf(0.0, 0x7E0, b"\x19\x02\xaf"), sf(0.01, 0x7E8, b"\x59\x02\xff"),
             sf(0.02, 0x600, b"\x19\x02\xaf"), sf(0.03, 0x608, b"\x59\x02\xff"),
             sf(10.0, 0x7E0, b"\x11\x01"), sf(10.004, 0x7E8, b"\x51\x01")]
    if burst:
        lines.insert(4, sf(1.0, 0x7DF, b"\x10\x82"))
    t = 10.01
    while t < 20.0:
        lines.append(sf(t, 0x7E0, b"\x10\x01"))
        if not gone[0] <= t - 10.0 < gone[1]:
            lines.append(sf(t + 0.004, 0x7E8, b"\x50\x01\x00\x32\x01\xf4"))
            break
        t += every
    if free_s is not None:
        lines.append(sf(t + free_s, 0x7DF, b"\x10\x81"))
    if beside_s is not None:
        woke = t + beside_s
        lines += [sf(woke, 0x600, b"\x10\x01"), sf(woke + 0.004, 0x608, b"\x50\x01\x00\x32\x01\xf4")]
    after = b"\x59\x02\xff" + codes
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


def off_capture(answered=4, silent=3, clear_at=None, restart=False):
    lines = [sf(0.0, 0x7E0, b"\x19\x02\xaf"), sf(0.01, 0x7E8, b"\x59\x02\xff")]
    t = 10.0
    for k in range(answered + silent):
        lines.append(sf(t, 0x7E0, b"\x10\x01"))
        if k < answered:
            lines.append(sf(t + 0.004, 0x7E8, b"\x50\x01\x00\x32\x01\xf4"))
        t += 0.5
    if restart:
        lines.append(sf(t, 0x7E0, b"\x11\x01"))
    if clear_at is not None:
        lines.append(sf(clear_at if clear_at > 0 else t + 0.1, 0x7E0, b"\x14\xff\xff\xff"))
    return lines


def off_selftest():
    def failed(lines):
        return sorted(name for name, ok, _ in judge_off(lines, 0x7E8) if not ok)

    reset_midway = off_capture(answered=2, silent=2) + [
        sf(11.5, 0x7E0, b"\x10\x01"), sf(11.504, 0x7E8, b"\x50\x01\x00\x32\x01\xf4"),
        sf(12.0, 0x7E0, b"\x14\xff\xff\xff")]
    late_clear_reply = off_capture(answered=1, silent=3) + [
        sf(11.55, 0x7E0, b"\x04"), sf(11.604, 0x7E8, b"\x44"),
        sf(12.0, 0x7E0, b"\x14\xff\xff\xff"), sf(12.004, 0x7E8, b"\x54")]
    negative_answer = off_capture(answered=1, silent=2) + [
        sf(11.5, 0x7E0, b"\x10\x01"), sf(11.504, 0x7E8, b"\x7f\x10\x22"),
        sf(12.0, 0x7E0, b"\x14\xff\xff\xff")]
    slow_clear = off_capture(clear_at=-1) + [
        sf(13.7, 0x7E8, b"\x7f\x14\x78"), sf(18.7, 0x7E8, b"\x7f\x14\x78"), sf(23.7, 0x7E8, b"\x54")]
    stuck_clear = off_capture(clear_at=-1) + [sf(13.7, 0x7E8, b"\x7f\x14\x78")]
    refused_clear = off_capture(clear_at=-1) + [sf(13.7, 0x7E8, b"\x7f\x14\x22")]
    retried_clear = refused_clear + [sf(14.0, 0x7E0, b"\x14\xff\xff\xff")]
    cases = [
        ("a key-off then the clear", off_capture(clear_at=-1), []),
        ("a 14 answered 78 twice then 54", slow_clear, []),
        ("a 14 answered 78 and never again", stuck_clear, ["14 7E0"]),
        ("a 14 refused, once", refused_clear, []),
        ("a refused 14 sent again", retried_clear, ["14 7E0"]),
        ("a clear's 44 inside the last poll's window", late_clear_reply, []),
        ("a 7F 10 22 answering a poll", negative_answer, ["clear", "key off"]),
        ("a key-off with no clear", off_capture(), ["clear"]),
        ("a clear before the key-off", off_capture(clear_at=11.0), ["clear"]),
        ("a clear after two unanswered polls only", off_capture(silent=2, clear_at=-1), ["clear", "key off"]),
        ("a module silent from the first poll", off_capture(answered=0, silent=5), ["key off"]),
        ("a silent module cleared", off_capture(answered=0, silent=5, clear_at=-1), ["clear", "key off"]),
        ("a canceled run, no clear", off_capture(answered=2, silent=2), ["key off"]),
        ("an answer resetting the count", reset_midway, ["clear", "key off"]),
        ("a restart close in an ignition-off run", off_capture(clear_at=-1, restart=True), ["no restart"]),
    ]
    bad = 0
    for name, lines, want in cases:
        got = failed(lines)
        if got != want:
            bad += 1
            print("selftest: ignition off: %s: failed %s, want %s" % (name, got, want))
    late = sorted(name for name, ok, _ in judge_off(since_lines(off_capture(clear_at=-1), 5.0), 0x7E8, 5.0)
                  if not ok)
    if late != ["since"]:
        bad += 1
        print("selftest: ignition off: --since after the code reads: failed %s, want ['since']" % late)
    return bad, len(cases) + 1


def selftest():
    def failed(lines):
        return sorted(name for name, ok, _ in judge(lines, 0x7E8) if not ok)

    cases = [
        ("a clean close", capture(), []),
        ("a module that never restarts", capture(gone=(0, 0)), ["restart"]),
        ("a module that never came back", capture(gone=(0.0, 99.0)), ["restart"]),
        ("a code left", capture(codes=b"\xc4\x01\x00\x09"), ["codes 608"]),
        ("two codes left", capture(codes=b"\xc4\x01\x00\x09\xc1\x00\x00\x09"), ["codes 608"]),
        ("a record no status bit of core's mask marks", capture(codes=b"\xc4\x01\x00\x50"), []),
        ("an engine start", capture(rpm=700), ["engine"]),
        ("a module beside left to S3", capture(beside_s=None), ["beside"]),
        ("a module beside back 3 s after the restart", capture(beside_s=3.0), ["beside"]),
        ("a module beside woken during the restart", capture(beside_s=-3.0), ["beside"]),
        ("a restart quicker than the answer wait", capture(gone=(0.0, 0.1), every=0.118), []),
        ("a burst's modules freed at the restart", capture(burst=True, free_s=0.05), []),
        ("a burst's modules never freed", capture(burst=True), ["free"]),
        ("a burst's modules freed after a 10 01", capture(burst=True, free_s=0.2), ["free"]),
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
    if judge(["no frames"], 0x7E8) != [("reset", False, "no 11 01 to 7E0")]:
        bad += 1
        print("selftest: an empty capture")
    spoiled = capture(gone=(0, 0)) + [x.replace("(", "(10", 1) for x in capture()]
    window = since_lines(spoiled, 100.0)
    if failed(window) != [] or len(window) != len(capture()):
        bad += 1
        print("selftest: --since window")
    late = [name for name, ok, _ in judge(since_lines(capture(), 5.0), 0x7E8, 5.0) if not ok]
    if late != ["since"]:
        bad += 1
        print("selftest: --since after the code reads: failed %s, want ['since']" % late)
    more, count = off_selftest()
    bad += more
    print("selftest: %d of %d failed" % (bad, len(cases) + 4 + count))
    return 1 if bad else 0


def main(argv):
    p = argparse.ArgumentParser(
        description="Judge a candump log of a run's close against the pass list: the last "
                    "11 01 to the run's module answered 51 01, its 10 01 polls unanswered "
                    "and then answered (the restart), every other module read before the run "
                    "answering a 10 01 within 2.5 s of that answer and asked none before it, "
                    "after a 10 82 burst a functional 10 81 at that answer before any 10 01, "
                    "no code after the run on any module whose codes were read before it, "
                    "no engine start. With --close ignition_off: 10 01 polls answered at "
                    "least once and then unanswered 3 in a row, the clear only after that, "
                    "no 11 01; a module silent from its first poll is never judged off.")
    sub = p.add_subparsers(dest="command", required=True)
    check = sub.add_parser("check", help="judge a candump -L log; exit 1 on any FAIL")
    check.add_argument("log")
    check.add_argument("--rx", default="7E8", help="the run's module's reply ID (hex)")
    check.add_argument("--close", choices=("restart", "ignition_off"), default="restart",
                       help="the plan's declared close")
    check.add_argument("--since", type=float, default=None,
                       help="judge only frames stamped at or after this candump time: one step of a "
                            "combined log, so an earlier clear-all cannot spoil it")
    sub.add_parser("selftest")
    args = p.parse_args(argv)
    if args.command == "selftest":
        return selftest()
    with open(args.log, encoding="utf-8", errors="replace") as f:
        lines = since_lines(f, args.since)
    judged = judge_off if args.close == "ignition_off" else judge
    results = judged(lines, int(args.rx, 16), args.since)
    print("note: candump drops about 3%% of frames; a FAIL on one missing frame is worth a second capture%s"
          % ("" if args.since is None else "; judging only frames from %.3f on" % args.since))
    return report(results)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
