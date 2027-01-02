"""Dump, flash, restore or recover a module with a plugin's plan, the
person's word for each confirmation a flag: nothing is asked here that
havne-cli would ask, so every flag is the person's own.

    python flash.py <uri> <plugin.json> <folder> dump --plan dump-code \\
        --consent-store consent.json --parked --may-unlock --may-clear

The folder holds the copies and the flash journals (Session(journal_folder=)),
so every run below is started without naming it. Each warning is printed
as it comes, a write held past its first erase among them. Exits:

    0  the run saved, wrote or recovered
    1  the run ended short (RunEnded); it says when recover is next (the
       end holds, or the module's recovery is needed or unreadable)
    2  the start was refused (core's Error, or a ValueError), nothing
       sent; or the module's conversation didn't talk
    3  the run's end couldn't be read (an Error from result(), or after
       --seconds passed from Operation.state() or recover_next()): check
       the module with recover
    4  --seconds passed: short of its first erase the session's close
       stops the run; past it the write was held to its own end, which is
       printed with its warnings (recover when Operation.recover_next()
       says so)

A usage error (restore with no --image among them) is argparse's exit 2."""

import argparse
import sys
import time
import warnings

import havne


def shared(parser):
    """The one block of the person's words, each a keyword every plan takes"""
    words = parser.add_argument_group("the person's words")
    words.add_argument("--parked", action="store_true",
                       help="the vehicle is parked: ignition on, engine off by the key")
    words.add_argument("--battery-support", action="store_true",
                       help="a charger in its power-supply mode holds the battery up")
    words.add_argument("--may-unlock", action="store_true", help="the run may unlock")
    words.add_argument("--may-clear", action="store_true",
                       help="the plan's own clear of trouble codes may go out")
    words.add_argument("--keep-codes", action="store_true",
                       help="a write leaves the codes it set (clear_caused=False)")
    words.add_argument("--same-car", action="store_true",
                       help="this is the car the journal's flash began on")


def keywords(args):
    """The shared block as the Session's keywords; a dump clears no caused
    code by default, so --keep-codes reaches the writes alone"""
    out = {"parked": args.parked, "battery_support": args.battery_support,
           "may_unlock": args.may_unlock, "may_clear": args.may_clear}
    if args.command != "dump":
        out["clear_caused"] = not args.keep_codes
    if args.command in ("flash", "recover"):
        out["same_car"] = args.same_car
    return out


def parse(argv):
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("uri", help="the session's URI, e.g. j2534://<dll>")
    parser.add_argument("plugin", help="the plugin's file")
    parser.add_argument("folder", help="the copies' and journals' folder")
    parser.add_argument("command", choices=("dump", "flash", "restore", "recover"))
    parser.add_argument("--plan", required=True, help="the plan's id in the plugin")
    parser.add_argument("--consent-store", required=True,
                        help="the consent store the person gave the plugin's terms in")
    parser.add_argument("--image", help="restore, recover: a copy's name in the folder")
    parser.add_argument("--own-restore", action="store_true",
                        help="flash: you hold a restore of your own")
    parser.add_argument("--seconds", type=float,
                        help="the wait for the end (none: until the run ends); past the "
                        "first erase the write is held to its end")
    shared(parser)
    args = parser.parse_args(argv)
    if args.command == "restore" and args.image is None:
        parser.error("restore needs --image, a copy's name in the folder")
    return args


def say(message, category, filename, lineno, file=None, line=None):
    """Each warning on stderr as it comes, none held back to the run's end"""
    check = getattr(message, "check", category.__name__)
    print(f"flash: warning {check}: {message}", file=sys.stderr, flush=True)


def started(s, args):
    words = keywords(args)
    if args.command == "dump":
        return s.dump(args.plan, **words)
    if args.command == "flash":
        return s.flash(args.plan, own_restore=args.own_restore or None, **words)
    if args.command == "restore":
        return s.restore(args.plan, image=args.image, **words)
    until = time.monotonic() + 10
    # trap: the start reads the folder's journals a moment after it: give them that moment
    while (time.monotonic() < until and
           not any(r.state in ("needed", "unreadable") for r in s.recoveries())):
        time.sleep(0.1)
    while True:
        try:
            return s.recover(args.plan, image=args.image, **words)
        except havne.Error as refused:
            # trap: TOO_SOON, the car's VIN may still be read; start again once it is in
            if refused.name != "TOO_SOON" or time.monotonic() > until:
                raise
            time.sleep(0.1)


def lost_end(lost):
    """Exit 3: the run's end couldn't be read"""
    print(f"flash: the run's end couldn't be read: {lost}; check the module with "
          "recover", file=sys.stderr)
    return 3


def run(s, args):
    """The run's exit (the docstring's), its end printed"""
    try:
        op = started(s, args)
    except havne.Error as refused:
        reason = f" ({refused.reason})" if refused.reason else ""
        print(f"flash: refused{reason}: {refused.detail or refused.words}", file=sys.stderr)
        return 2
    except ValueError as wrong:
        print(f"flash: {wrong}", file=sys.stderr)
        return 2
    try:
        state = op.result(args.seconds)
    except havne.RunEnded as short:
        print(f"flash: {short}", file=sys.stderr)
        if short.recover_next:
            print("flash: run it again as recover", file=sys.stderr)
        return 1
    except havne.Error as lost:
        return lost_end(lost)
    except TimeoutError as late:
        print(f"flash: {late}", file=sys.stderr)
        try:
            end = op.state().end
            again = end != "none" and op.recover_next()
        except havne.Error as lost:
            return lost_end(lost)
        if end == "none":
            print("flash: the run hasn't reached its first erase: the session's close "
                  "stops it", file=sys.stderr)
        else:
            print(f"flash: the run ended {end}", file=sys.stderr)
            if again:
                print("flash: run it again as recover", file=sys.stderr)
        return 4
    print(f"{state.end} {state.name}".rstrip())
    return 0


def main(argv=None):
    args = parse(argv)
    plugin = havne.Plugin(args.plugin)
    with warnings.catch_warnings():
        warnings.simplefilter("always", havne.OperationWarning)
        warnings.showwarning = say
        with havne.Session(args.uri, plugin=plugin, journal_folder=args.folder) as s:
            with havne.ConsentStore(args.consent_store) as store:
                s.apply_consent(store)
            s.start()
            ecu = next(iter(plugin.conversation_ecus()))
            until = time.monotonic() + 20
            while s.conversation(ecu).state != "talking":
                if time.monotonic() > until:
                    print("flash: the module's conversation didn't talk", file=sys.stderr)
                    return 2
                time.sleep(0.1)
            return run(s, args)


if __name__ == "__main__":
    sys.exit(main())
