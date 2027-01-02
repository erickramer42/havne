"""Dump, flash, restore or recover a module with a plugin's plan, the
person's word for each confirmation a flag: nothing is asked here that
havne-cli would ask, so every flag is the person's own.

    python flash.py <uri> <plugin.json> <folder> dump --plan dump-code \\
        --consent-store consent.json --parked --may-unlock --may-clear

The folder holds the copies and the flash journals (Session(journal_folder=)),
so every run below is started without naming it. Exit 0 when the run
saved, wrote or recovered; 1 when it ended short (RunEnded), and says when
recover is next; 2 when core refused the start, nothing sent."""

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
    parser.add_argument("--seconds", type=float, default=120, help="the wait for the end")
    shared(parser)
    return parser.parse_args(argv)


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


def main(argv=None):
    args = parse(argv)
    plugin = havne.Plugin(args.plugin)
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
        try:
            with warnings.catch_warnings(record=True) as told:
                warnings.simplefilter("always", havne.OperationWarning)
                try:
                    state = started(s, args).result(args.seconds)
                finally:
                    for w in told:
                        check = getattr(w.message, "check", w.category.__name__)
                        print(f"flash: warning {check}: {w.message}", file=sys.stderr)
        except havne.Error as refused:
            reason = f" ({refused.reason})" if refused.reason else ""
            print(f"flash: refused{reason}: {refused.detail or refused.words}",
                  file=sys.stderr)
            return 2
        except havne.RunEnded as short:
            print(f"flash: {short}", file=sys.stderr)
            if short.recover_next:
                print("flash: run it again as recover", file=sys.stderr)
            return 1
    print(f"{state.end} {state.name}".rstrip())
    return 0


if __name__ == "__main__":
    sys.exit(main())
