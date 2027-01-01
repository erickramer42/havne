import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.dont_write_bytecode = True
from cli_kit import workers  # noqa: E402

HERE = Path(__file__).resolve().parent
FIX = (HERE / "fixtures").as_posix()
TALKER3 = f"{FIX}/plugins/talker3.json"
NAMES = {
    "fix": FIX, "plugins": (HERE.parent / "plugins").as_posix(), "sha": "0123456789abcdef" * 4, "zeros": "0" * 64,
    "operation": f"{FIX}/plugins/operation.json", "early": f"{FIX}/recording/pull-early",
    "talker3": f"stream|mock://x?profile=plugin.talker3.base|--plugin|{TALKER3}",
    "consent": f"plugins|consent|{TALKER3}", "obdb": "signals|import|obdb|a.json|--out|b.json",
    "absent": "havne-cli: --ecu 0x7FF can't be addressed on this URI: ?did= belongs to the uds-generic profile"}

ROWS = """
stream
stream|mock://x|--count|0
stream|mock://a|mock://b
stream|mock://x|--label|lap
stream|mock://x|--pick|all => --pick takes 'ranked'
stream|mock://x|--together|obd2,,obd2 => --together takes one list of profiles
stream|mock://x|--together|obd2,obd2-modules => obd2 or obd2-modules once, not both
log|mock://x|out|--together|obd2,plugin.x.base => --together names 'plugin.x.base', which isn't among what was given: obd2, obd2-modules
stream|mock://x|--together|obd2|--plugin => --plugin takes a package
dump => dump needs a URI
monitors => monitors needs a URI
monitors|mock://x|--ecu|zz => --ecu takes a CAN ID in hex
monitors|mock://x|--timeout|0 => --timeout takes seconds
monitors|mock://x|--bogus => unexpected '--bogus'
monitors|mock://a|mock://b => monitors takes one URI
dump|mock://x|--out|d => --plugin <pkg>
dump|mock://x|--yes|--yes => --yes is given once
dump|mock://x|--consent|0123456z => the 64-digit fingerprint
stream|mock://x|--consent|0123456 => the 64-digit fingerprint
dump|mock://x|--out|a|--out|b => --out takes one folder
dump|mock://x?profile=plugin.copier.base|--plugin|{operation}|--out|d => name one with --operation
dump|mock://x?profile=plugin.copier.base|--plugin|{operation}|--out|d|--operation|none => the plugin declares no dump plan 'none'
dump|mock://x|--plugin|{operation}|--out|d|--operation|none => the plugin declares no dump plan 'none'
dumps|verify => dumps takes verify <file>
flash => flash needs a URI
flash|mock://x|--image|{sha} => --plugin <pkg>
flash|mock://x|--plugin|p|--image|0123 => 64 hex digits
flash|mock://x|--plugin|p|--image|{sha}|--image|{sha} => names each image once
flash|mock://x|--own-restore|f|--own-restore => given once
restore|mock://x|c|--plugin|p|--image|{sha}|--own-restore => --own-restore is flash's
recover|mock://x|--plugin|p|--keep-codes|--clear-caused => --keep-codes keeps the codes --clear-caused clears
recover|mock://x|--plugin|p|--image|{sha} => with no --image
flash|mock://x|--plugin|p|--image|{sha}|--raw|f => --raw is restore's
restore|mock://x|c|--plugin|p|--raw|f|--image|{sha} => restore needs one image
restore|mock://x|--plugin|p|--raw|f => --image <sha256>
recover|mock://x|--plugin|p|--raw|f => no --raw
flash|mock://x|--plugin|p|--image|{sha}|--journal|j => --journal is recover's
flash|mock://x|--battery-support|--battery-support => --battery-support is given once
restore|mock://x|--yes|--yes => --yes is given once
recover|mock://x|--folder|a|--folder|b => --folder takes one folder
restore|mock://x|c|d => unexpected 'd'
flash|mock://x?profile=plugin.copier.base|--plugin|{operation}|--image|{sha}|--own-restore => the plugin declares no plan to flash
stream|mock://x?profile=mock|--together|obd2 => the URI's profile= isn't --together's, obd2
view|somewhere|--together|obd2 => --together goes with --frames
plugins|together => plugins together needs --together <profiles>
plugins|together|--together|obd2-modules|--out|a|--out|b => unexpected '--out'
plugins|together|--together|obd2 => obd2 alone is the built-in set
stream|mock://x|--seconds|31622401
stream|mock://x?profile=obd2|--signals|{fix}/signals/extras.json
conditions|check => conditions check takes a condition file
conditions|check|{fix}/conditions/example.json|--plugin|{plugins}/example-sim => --plugin needs --variant to name one of its variants: base, my2019
stream|mock://x|--conditions|a.json|--conditions|b.json => --conditions takes one condition file
log|mock://x|f|--armed => --armed goes with --conditions
signals => signals takes check <file>
signals|expr|a + b => signals expr takes --signals
signals|expr|--signals|{fix}/signals/chain.json|oil|--value|oli=1 => --value oli: the expression reads 'oli', which no signal is
signals|expr|--plugin|{plugins}/example-sim|oil_temp => --plugin needs --variant to name one of its variants: base, my2019
signals|import|obdb|a.json => signals import obdb needs --out <file>
{obdb}|--year|1979 => --year takes a model year, 1980 to 2100
{obdb}|--wmi|ZZZ => --wmi and --years go with --plugin
{obdb}|--plugin|--years|2015-2020 => --years goes with --wmi
{obdb}|--plugin|--wmi|ZZI => --wmi takes manufacturer codes
{obdb}|--plugin|--wmi|ZZZ|--years|2020-2015 => --years takes <from>-<to>
{obdb}|--plugin|--wmi => unexpected '--wmi'
sim|mock://sim|--on|vcan0|--signals
plugins|terms|{fix}/plugins/talker3.json|--fast
{consent}|--give => plugins consent takes
{consent}|--give|db4d12bb => --give takes the 64-digit fingerprint
{consent}|--give|zz4d12bbe83a964b459ad80c43f8f190c586ed452b55c004028a49c6ef97b1f5 => --give takes the 64-digit fingerprint
{consent}|--give|{zeros} => --give does not match this plugin (its fingerprint begins
{talker3}|--unlock => --unlock takes <ecu>:<level>
{talker3}|--unlock|pcm01 => --unlock takes <ecu>:<level>: the plugin's
{talker3}|--unlock|bcm:01 => talks to no ECU 'bcm'
{talker3}|--unlock|pcm:02 => a security level is odd
{talker3}|--unlock|pcm:03 => declares no level 03 for 'pcm'
stream|mock://x|--unlock|pcm:01 => give it with --plugin
stream|mock://x?profile=plugin.example-sim.base|--plugin|{plugins}/example-sim|--unlock|pcm:01 => reads signals only
stream|mock://x|--security-store|s.json => go with --unlock
log|mock://x|f|--consent-store|a|--consent-store|b => --consent-store takes one file
triage|mock://x|--plugin|a|--plugin|b => --plugin takes one package
triage|mock://demo|--timeout|0 => --timeout takes seconds (1 to 3600), not '0'
triage|mock://demo|--nope => unexpected '--nope'
triage|mock://demo|mock://demo => unexpected 'mock://demo'
triage|--text => triage needs a URI
plugins|list|x|--fast => unexpected '--fast'
plugins|check|x|--on| => plugins check takes <pkg>
plugins|match|x|--vin|FAKEJ2534VIN00001
plugins|wrap|a.json => plugins wrap needs --out <pkg>
plugins|wrap|--out|b.json
plugins|put|a.json|f.json|--variant|v|--variant|w|--out|b.json
plugins|drop|a.json|--out|b.json
stream|mock://x?profile=obd2|--plugin|{plugins}/example-sim
stream|mock://x?profile=plugin.example-sim.base|--plugin|{plugins}/example-sim|--signals|{fix}/signals/extras.json
sim|mock://sim|--on|vcan0|--plugin|{plugins}/example-sim
sim|mock://sim|--on|vcan0|--signals|a.json|--plugin|p => --signals and --plugin each give the profile
vin|FAKEJ2534VIN00001
layout
dtc|P5301
dtc|P0301|P0420
sim|mock://sim|--on|vcan0|--seconds|0
sim|mock://sim|--on|vcan0|--elm327|tcp:0
sim|mock://sim|--elm327|tcp:0|--desk-bus
sim|mock://sim|--elm327|udp:35000
clear|--yes
clear|mock://x|--yes|--moving
clear|mock://x|--yes|--force
clear|mock://x|--uds => it needs --yes
clear|mock://x|--yes|--ecu|7E8 => give --uds
clear|mock://x|--uds|--yes|--ecu => a module's reply ID
enhanced-codes
dids|mock://x|1|2|3|4|5|6|7 => 1 to 6 DIDs
enhanced-codes|mock://a|mock://b
enhanced-codes|mock://x|--mask|100 => --mask takes one byte in hex
enhanced-codes|mock://x|--mask|00 => --mask takes one byte in hex, 01 to FF
enhanced-codes|mock://x|--ecu|7E8x => --ecu takes a CAN ID in hex
enhanced-codes|mock://x|--timeout|0 => --timeout takes seconds
view => view needs a recording's folder
view|x|--columns|10001 => --columns takes 1 to 10000
view|x|--align-on|sideways => --align-on takes rise:<signal>:<level>
view|x|--align-on|marker:pull|--hysteresis|5 => --hysteresis goes with --align-on rise: or fall:
view|x|--align-on|rise:RPM:1|--hysteresis|-1 => --hysteresis takes 0 or more
view|x|y|--align-on|pull:1,2,3 => one for each of the 2
view|x|--from|5|--to|5 => --from must come before --to
view|x|--at|soon => --at takes seconds
view|x|--span|5:3 => --span takes A:B
view|x|--align-on|pull:1|--stretch-level|pull-gain=some => --stretch-level takes <key>=<value>
view|x|--stretches|--role|brake=Pedal => --role takes throttle=, load=, speed= or rpm=
view|x|--stretches|--pull-end|top => --pull-end takes lift or top-speed
view|x|--pull-end|lift => --pull-end and --units go with
view|x|--stretches|--pull-end => unexpected '--pull-end'
view|x|--stretches|--units|furlongs => --units takes metric or imperial
view|{early}|--align-on|rise:Boost:1
view|{early}|--align-on|rise:VIN:1
view|{early}|--from|100
view|{early}|--span|1:1000
view|{early}|--stretches|--role|throttle=VIN
view|x|--plugin|a => --profile, --signals and --plugin go with --frames
view|x|--frames|--signals|a.json|--plugin|b => --signals or --plugin, not both
view|{early}|--frames|--profile|obd2|--signals|{fix}/signal-files/daily-driver-extras.json
view|{early}|--frames|--profile|obd2|--plugin|{plugins}/example-sim
info
info|x|y
info|x|--gap|0
info|x|--rate-drop|1
info|x|--fast
info|x|--conditions|a.json|--conditions|b.json => --conditions takes one condition file
info|x|--conditions|a.json|--profile|obd2|--profile|mock => --profile takes one profile name
frames => frames needs a recording's folder
export|rec => export needs a recording's folder and the file to write
import|bus.log|rec => import takes candump or csv
health|mock://x => health needs a URI or a recording's folder, and the file to write
conditions|check| => conditions check takes a condition file
conditions|check|--profile|obd2 => conditions check takes a condition file
conditions|check|a.json|b.json => conditions check takes one file
conditions|check|a.json|--signals => --signals takes one signal file
conditions|check|a.json|--signals|s.json|--signals|t.json => --signals takes one signal file
conditions|check|a.json|--profile|obd2|--profile|mock => --profile takes one profile name
conditions|check|a.json|--signals|s.json|--profile|obd2 => conditions check takes one of --signals, --profile and --plugin
conditions|check|a.json|--plugin|p|--profile|obd2 => conditions check takes one of --signals, --profile and --plugin
conditions|check|a.json|--plugin|p|--signals|s.json => conditions check takes one of --signals, --profile and --plugin
conditions|check|a.json|--plugin|p|--plugin|q => --plugin takes one package
conditions|check|a.json|--plugin|p|--variant => --variant takes one variant's id
conditions|check|a.json|--fast => unexpected '--fast'
conditions|check|a.json|--variant|base => --variant names a --plugin's variant
frames|a|b => frames takes one recording
frames|a|--to|0 => --to takes seconds after 0
frames|a|--from|2|--to|1 => --to comes before --from
frames|a|--from|-1 => --from takes seconds, 0 or more
frames|a|--raw => unexpected '--raw'
frames|a|--from => unexpected '--from'
health|mock://x|out => health needs --format
health|mock://x|out|--format|pdf => --format takes json or text
health|mock://x|out|--format|json|--units|si => --units takes metric or imperial
health|mock://x|out|--format|json|--from|1 => --from and --to take a recording's seconds, not a session's
health|mock://x|out|--format|json|--to|5 => --from and --to take a recording's seconds, not a session's
health|rec|out|--format|json|--seconds|5 => --seconds, --signals and --plugin are a live session's: a recording reads with its own set
health|rec|out|--format|json|--signals|5 => --seconds, --signals and --plugin are a live session's: a recording reads with its own set
health|rec|out|--format|json|--plugin|5 => --seconds, --signals and --plugin are a live session's: a recording reads with its own set
health|mock://x|out|--format|json|--signals|a.json|--plugin|p => --signals and --plugin each give the profile: one at a time
health|mock://x|out|--format|json|--seconds|0 => --seconds takes a whole number from 1 to 86400
health|mock://x|out|--format|json|--seconds|86401 => --seconds takes a whole number from 1 to 86400
health|mock://x|out|--format|json|--seconds|1.5 => --seconds takes a whole number from 1 to 86400
health|rec|out|--format|json|--from|5|--to|5 => --to comes after --from
health|rec|out|--format|json|--to|0 => --to takes seconds after 0
health|rec|out|--format|json|--from|-1 => --from takes seconds, 0 or more
health|mock://x|out|--format|json|--baseline| => --baseline takes a recording's folder
health|rec|out|--format|json|more => health takes one session or recording and one file
health|rec|out|--format|json|--raw => unexpected '--raw'
log|mock://x => log needs a URI and a folder for the recording
log|mock://x| => log takes a folder
log|mock://x|a|b => log takes a URI and a folder
log|mock://x|a|--signal| => --signal takes a signal's name
log|mock://x|a|--signal => unexpected '--signal'
log|mock://x|a|--seconds|0 => --seconds takes a whole number from 1 to 31622400
log|mock://x|a|--seconds|2s => --seconds takes a whole number from 1 to 31622400
log|mock://x|a|--seconds|31622401 => --seconds takes a whole number from 1 to 31622400
log|mock://x|a|--seconds|18446744073710 => --seconds takes a whole number from 1 to 31622400
log|mock://x|a|--signals|s|--plugin|p => --signals and --plugin each give the profile: one at a time
log|mock://x|a|--conditions| => --conditions takes one condition file
log|mock://x|a|--conditions|c.json|--conditions|d.json => --conditions takes one condition file
log|mock://x|a|--signal|RPM|--min-sweep|0 => --min-sweep takes a whole number of ms from 1 to 60000
log|mock://x|a|--signal|RPM|--min-sweep|60001 => --min-sweep takes a whole number of ms from 1 to 60000
log|mock://x|a|--signal|RPM|--min-sweep|-1 => --min-sweep takes a whole number of ms from 1 to 60000
log|mock://x|a|--signal|RPM|--min-sweep|1.5 => --min-sweep takes a whole number of ms from 1 to 60000
log|mock://x|a|--min-sweep|250 => --min-sweep goes with --signal or --pick ranked
export|rec|out => export needs --format
export|rec|out|--format|blf => --format takes folder, csv, pcapng or asc
export|rec|out|--format|asc|--rows|100 => --layout, --rows, --units and --signal go with --format csv
export|rec|out|--layout|wide|--format|folder => --layout, --rows, --units and --signal go with --format csv
export|rec|out|--format|csv|x => export takes one recording and one file
export|rec|out|--format|csv|--from|-1 => --from takes seconds, 0 or more
export|rec|out|--format|csv|--to|0 => --to takes seconds after 0
export|rec|out|--format|csv|--from|5|--to|5 => --to comes after --from
export|rec|out|--format|csv|--scrub => unexpected '--scrub'
export|rec|out|--format|csv|--layout|tall => --layout takes wide or long
export|rec|out|--format|csv|--rows|0 => --rows takes sweep or a number of milliseconds, 1 to 86400000
export|rec|out|--format|csv|--rows|86400001 => --rows takes sweep or a number of milliseconds, 1 to 86400000
export|rec|out|--format|csv|--rows|ms => --rows takes sweep or a number of milliseconds, 1 to 86400000
export|rec|out|--format|csv|--units|si => --units takes metric or imperial
export|rec|out|--format|csv|--signal| => --signal takes a signal's name
export|rec|out|--format|csv|--layout|long|--signal|RPM => --rows, --units and --signal go with the wide layout
export|rec|out|--format|csv|--layout|long|--units|metric => --rows, --units and --signal go with the wide layout
export|rec|out|--format|csv|--estimate => --estimate writes no file: give no file to write
export|rec|--format|pcapng|--estimate => --estimate sizes the wide CSV: --format csv, no --layout long
export|rec|--format|csv|--layout|long|--estimate => --estimate sizes the wide CSV: --format csv, no --layout long
export|rec|--format|csv => export needs a recording's folder and the file to write
import => import takes candump or csv
import|candump|bus.log => import needs the log and the folder to make
import|candump|a|b|c => import takes one log and one folder
import|candump|a|b|--map|m.json => unexpected '--map'
import|csv|log.csv|--map|m.json => import needs the file and the folder to make
import|csv|a|b|c|--map|m.json => import takes one file and one folder
import|csv|a|b|--map => unexpected '--map'
import|csv|a|b|--map|m.json|--interface|can0 => unexpected '--interface'
signals|expr => signals expr takes --signals <file> or --plugin <pkg>
signals|expr|--signals|f.json|--plugin|p => signals expr takes --signals <file> or --plugin <pkg>
signals|expr|--signals => --signals takes one signal file
signals|expr|--signals|a|--signals|b => --signals takes one signal file
signals|expr|--plugin => --plugin takes one package
signals|expr|--plugin|p|--variant => --variant takes one variant's id
signals|expr|--signals|f.json|--variant|base => --variant names a --plugin's variant
signals|expr|--signals|f.json|a|b => signals expr takes one expression: quote it whole
signals|expr|--signals|f.json|--fast => unexpected '--fast': an expression that starts with -- goes in parentheses
signals|expr|--signals|f.json|a|--key => --key takes one signal's key
signals|expr|--signals|f.json|--key|boost => --key goes with an expression: the signal it is for
signals|expr|--signals|f.json|a|--key|Boost => --key takes a signal's key: 1 to 31 of a-z, 0-9 and _
signals|expr|--signals|f.json|a|--key|kkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkk => --key takes a signal's key: 1 to 31 of a-z, 0-9 and _
signals|expr|--signals|f.json|--value|a=1 => --value goes with an expression
signals|expr|--signals|f.json|a|--value => --value takes <name>=<number>[@<age in seconds>]
signals|expr|--signals|f.json|a|--value|a => --value takes <name>=<number>[@<age in seconds>]
signals|expr|--signals|f.json|a|--value|a=1|--value|a=2 => --value gives 'a' two values
dids => dids needs a URI
dids|mock:// => dids reads 1 to 6 DIDs in one request, not 0
dids|mock://|ZZZZ => a DID is two bytes in hex, not 'ZZZZ'
dids|mock://|--bogus => unexpected '--bogus'
dids|mock://|--ecu|zz|F190 => --ecu takes a CAN ID in hex, not 'zz'
dids|mock://|--timeout|0|F190 => --timeout takes seconds (1 to 3600), not '0'
dids|{replay}|F190|--ecu|7FF => {absent}
monitors|{replay}|--ecu|7FF => {absent}
enhanced-codes|{replay}|--ecu|7FF => {absent}
dump|mock://|--bogus => unexpected '--bogus'
dump|mock://|extra => unexpected 'extra'
dumps|x|--bogus => unexpected '--bogus'
"""
PLAY = """
play|mock://x|--to|vcan0|--seconds|31622401 => --seconds takes a whole number from 1 to 31622400
play|mock://x => play needs a URI and --to <interface>
play|vcan0|extra => unexpected 'extra'
""" if sys.platform.startswith("linux") else """
play|mock://x|--to|vcan0 => play needs Linux
play|vcan0|extra => play needs Linux
"""

def failed(cli, row, names):
    args, _, words = (s.format(**names) for s in row.partition(" => "))
    done = subprocess.run([cli] + (args.split("|") if args else []), capture_output=True, text=True,
                          encoding="utf-8", errors="replace", stdin=subprocess.DEVNULL, timeout=60)
    quiet = not done.stdout or "{replay}" in row and done.stdout.startswith('{"type":"start"') and \
        done.stdout.count("\n") == 1
    if done.returncode == 2 and quiet and words in done.stderr:
        return None
    return f"{args}: exit {done.returncode}, wants 2 and {words!r}: {done.stdout[:200]!r} {done.stderr[:300]!r}"

def main(cli):
    with tempfile.TemporaryDirectory(prefix="havne-cli-usage-") as folder:
        Path(folder, "frames.csv").write_text(
            "host_us,timestamp_us,id,flags,data\n0,0,0x7E8,0x0,41 55 80\n", "utf-8", newline="\n")
        names = dict(NAMES, replay=f"replay://{Path(folder).as_posix()}?profile=obd2&speed=max")
        rows = [""] + (ROWS + PLAY).split("\n")[1:]
        rows = rows[:1] + [r for r in rows if r]
        with ThreadPoolExecutor(workers(4)) as pool:
            why = [w for w in pool.map(lambda r: failed(cli, r, names), rows) if w]
    shown = subprocess.run([cli, "flash", "--help"], capture_output=True, text=True, timeout=60)
    if shown.returncode != 0 or "havne-cli flash <uri>" not in shown.stdout + shown.stderr \
            or "havne-cli stream" in shown.stdout + shown.stderr:
        why.append(f"flash --help: exit {shown.returncode} {shown.stdout!r} {shown.stderr!r}")
    print("\n".join(why) or f"ok    {len(rows)} refusals")
    return 1 if why else 0

if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
