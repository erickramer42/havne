// File/layer: cli/usage.cpp | havne-cli, the help text
// Testing: UNIT: CliUsageTest (ctest)
//
// Public headers only: what any program linking core can do.

#include "commands.h"
#include "common.h"

#include <cstdio>
#include <string>

namespace cmd {

namespace {

void usage_stream_plugins(FILE* to);

// stream's paragraph, after the synopsis
void usage_stream(FILE* to)
{
    std::fprintf(
        to,
        "stream   opens the session <uri> names (mock://, replay://, "
        "elm327://,\n"
        "         j2534:// on Windows and Linux, socketcan:// on Linux) and\n"
        "         writes its frames as JSON lines;\n"
        "         --values adds the values its profile decodes. Ends at "
        "Ctrl+C,\n"
        "         after N frames, after S seconds, or at a replay's last "
        "frame;\n"
        "         --until-scanned also once uds-generic's did= ranges are "
        "asked.\n"
        "         The start line of every stream but a replay://, mock://\n"
        "         included, anchors its clock: t0_utc_us is the UTC time, in\n"
        "         microseconds since 1970, read as the session's connect\n"
        "         ended, and t_us 0 fell in the t0_utc_within_us microseconds\n"
        "         before it (the connect's length; an adapter's t_us starts\n"
        "         as its connect ends, so close to t0_utc_us). clock names\n"
        "         the clock t_us counts on: CLOCK_BOOTTIME on Linux and\n"
        "         Android, QueryPerformanceCounter on Windows,\n"
        "         CLOCK_MONOTONIC_RAW on macOS and iOS. A replay://, whose\n"
        "         t_us is its recording's, has none of the three.\n"
        "         --record writes the session to a folder of its own in "
        "<folder>\n"
        "         (frames.csv, signals.csv, events.log), named for when it\n"
        "         started and the --label; each line typed meanwhile marks "
        "it.\n"
        "         --signals loads a signal file (stream and sim alike): its\n"
        "         profile, user.<name>, is the URI's when it names none.\n"
        "         A replay:// with neither reads with its recording's own\n"
        "         signals.json when its hash still matches and the URI\n"
        "         selects the recorded profile or none.\n"
        "         --values also writes a label line (id, key, label, t_us)\n"
        "         when the session settles a signal's label (an O2 sensor's\n"
        "         \"O2 B1S1 Voltage\", from the car's own answer) or changes\n"
        "         it, t_us the newest frame's; a signal's name in the signals\n"
        "         line stays its identity. A replay:// shows the label its\n"
        "         recording's named line gave from that line's time on, the\n"
        "         label line coming with the first poll after it.\n"
        "         --conditions attaches a condition file: a conditions\n"
        "         line says which of its conditions the session can judge,\n"
        "         and a condition line follows each change, at its own time;\n"
        "         the end line's conditions_dropped counts the changes whose\n"
        "         line was dropped, with its frame or alone. The conditions\n"
        "         line comes again when a condition's signal turns out not\n"
        "         received, or arrives after all. A replay:// with no\n"
        "         --conditions judges by its recording's own conditions.json\n"
        "         when its hash still matches (the line's source says\n"
        "         recording).\n"
        "         --anomalies runs the frames check on the session's frames:\n"
        "         an anomalies line gives its thresholds (a --conditions\n"
        "         set's checks when a condition it can judge has a check\n"
        "         term), then an anomaly line each finding, on the\n"
        "         session's time, open while a gap, rate drop or overflow\n"
        "         is under way and again when it settles; the end line's\n"
        "         anomalies_dropped counts those with no line. The check\n"
        "         judges 512 IDs; past them a frame of a new ID is counted,\n"
        "         not judged, and the end line's check_ids_full says so\n"
        "         (true), with one line on stderr. With --conditions or a\n"
        "         recording's own conditions the end line's\n"
        "         conditions_ids_full counts the conditions with a check\n"
        "         term that read that full table.\n");
    usage_stream_plugins(to);
}

void usage_stream_plugins(FILE* to)
{
    std::fprintf(
        to,
        "         --plugin loads a plugin (a folder or a packed file) and\n"
        "         registers its variants as plugin.<id>.<variant>; the URI's\n"
        "         profile= names the one to read (a plugin with one variant\n"
        "         needs none). A plugin that talks to\n"
        "         a car (elm327://, j2534://) runs only with your consent\n"
        "         in the store (--consent-store names another than the\n"
        "         app's), and the session line says it. Without one a\n"
        "         terminal shows the terms and asks, recording your yes;\n"
        "         a script runs plugins consent first, and may name the\n"
        "         version with --consent <fingerprint> (the 64 digits),\n"
        "         which records nothing. log, dump, flash, restore and\n"
        "         recover take it the same way.\n"
        "         --together reads profiles as one set, merged in the\n"
        "         order named: obd2 (its signals) or obd2-modules (its\n"
        "         modules alone, so the emissions codes are still read),\n"
        "         a --plugin's variants and --signals files' profiles;\n"
        "         --plugin and --signals may then each be given more than\n"
        "         once. The session line names them and the merged set, a\n"
        "         note line follows for each thing the merge did, and no\n"
        "         plugin's code runs. log, sim and view --frames take it\n"
        "         the same way.\n"
        "         --unlock asks one security access level of one module the\n"
        "         plugin's code talks to (its ECU id and the level in hex,\n"
        "         one the plugin declares for it): once, when the code\n"
        "         talks, never again in the run. An unlock line says how\n"
        "         core took it, and a conversation line follows each change\n"
        "         of a module's report (state, level, outcome, failed\n"
        "         attempts, delay left). The attempts are counted in the\n"
        "         app's security.json, or the --security-store named, by\n"
        "         the module's serial, else the car's VIN, else --vehicle.\n"
        "         --pick ranked asks only the profile's ranked signals (the\n"
        "         ones a UI plots first: the app's default pick without its\n"
        "         gauges and ticks), and a focus line names them; a profile\n"
        "         that ranks none, a session that asks nothing (the mock, a\n"
        "         replay) and a pick core refuses leave the whole set asked,\n"
        "         said on standard error; a profile asked only what is\n"
        "         picked (a car-sized set) asks none then.\n"
        "         An adapter or a CAN interface holds the computer from\n"
        "         sleeping on its idle timer until the end, and the session\n"
        "         line says so (awake); --allow-sleep lets it sleep. A closed\n"
        "         lid still sleeps it. log holds it the same way.\n");
}

// log's paragraph, after stream's
void usage_log(FILE* to)
{
    std::fprintf(
        to,
        "log      records the session <uri> names to a folder of its own in\n"
        "         <folder>, as stream --record does, asking only the signals\n"
        "         --signal names (every one with none) so each is read as\n"
        "         often as the bus allows; export then takes those columns\n"
        "         by itself. --pick ranked adds the profile's ranked signals\n"
        "         to them, the recording naming them a pick, not a log's\n"
        "         focus; on a profile that ranks none or a session that asks\n"
        "         nothing it adds none (no names: the whole set, but a\n"
        "         profile asked only what is picked needs --signal or\n"
        "         --conditions). Writes a\n"
        "         log line every 10 s with the recording's size, no frames\n"
        "         or values. Runs until Ctrl+C, S seconds, a failed recording\n"
        "         or a replay's last frame; a lost link is logged and waited\n"
        "         out. --signals, --plugin and --conditions as stream's: the\n"
        "         recording holds the conditions' copy and each change, and\n"
        "         no condition line is written; a replay's own copy is\n"
        "         stream's alone. --armed writes only around the conditions\n"
        "         with record: a folder per window, from the condition's\n"
        "         before ahead of it to its after past the end, a recording\n"
        "         line as each opens (its folder) and as the log is armed\n"
        "         again; a file with no enabled condition that records is\n"
        "         refused at the start.\n");
}

// stream's and log's lines of the synopsis, its first
void usage_stream_log_synopsis(FILE* to)
{
    std::fprintf(
        to,
        "usage: havne-cli stream <uri> [--values] [--count N] [--seconds S]\n"
        "                         [--until-scanned] [--record <folder> "
        "[--label <name>]]\n"
        "                         [--signals <file> | --plugin <pkg>]\n"
        "                         [--together <profiles> [--plugin <pkg>]...\n"
        "                         [--signals <file>]...]\n"
        "                         [--conditions <file>] [--anomalies]\n"
        "                         [--pick ranked] [--allow-sleep]\n"
        "                         [--consent-store <path>]\n"
        "                         [--consent <fingerprint>]\n"
        "                         [--unlock <ecu>:<level> [--security-store "
        "<path>]\n"
        "                         [--vehicle <label>]]\n"
        "       havne-cli log <uri> <folder> [--signal <name>]... "
        "[--pick ranked]\n"
        "                      [--min-sweep <ms>] [--label <name>] "
        "[--seconds S]\n"
        "                      [--signals <file> | --plugin <pkg>] "
        "[--conditions <file>\n"
        "                      [--armed]] [--allow-sleep] "
        "[--consent-store <path>]\n"
        "                      [--consent <fingerprint>]\n"
        "                      [--together <profiles> [--plugin <pkg>]...\n"
        "                      [--signals <file>]...]\n");
}

// plugins' lines of the synopsis
void usage_plugins_synopsis(FILE* to)
{
    std::fprintf(
        to,
        "       havne-cli plugins list <pkg>...\n"
        "       havne-cli plugins check <pkg> [--on <vcan>]\n"
        "       havne-cli plugins match <pkg> --vin <VIN>\n"
        "       havne-cli plugins new <folder> --id <id>\n"
        "       havne-cli plugins pack <folder> --out <pkg>\n"
        "       havne-cli plugins wrap <signal-file> --out <pkg> [--id <id>]\n"
        "                      [--variant <id>]\n"
        "       havne-cli plugins put <pkg> <signal-file> [--variant <id>]\n"
        "                      --out <pkg>\n"
        "       havne-cli plugins drop <pkg> --variant <id> --out <pkg>\n"
        "       havne-cli plugins terms <pkg> [--json]\n"
        "       havne-cli plugins consent <pkg> --give <fingerprint>\n"
        "                      [--consent-store <path>]\n"
        "       havne-cli plugins consent --list [--consent-store <path>]\n"
        "       havne-cli plugins consent --withdraw <id> [<fingerprint>]\n"
        "                      [--consent-store <path>]\n"
        "       havne-cli plugins consent --withdraw-file <fingerprint>\n"
        "                      [--consent-store <path>]\n"
        "       havne-cli plugins together --together <profiles> "
        "[--plugin <pkg>]...\n"
        "                      [--signals <file>]... [--out <file>]\n");
}

// plugins' help
void usage_plugins(FILE* to)
{
    std::fprintf(
        to,
        "plugins  list says what each package holds, or why it's refused.\n"
        "         check reads one as a session would, then its value\n"
        "         fixtures: with --on (Linux), each answered by the\n"
        "         simulated ECU on that interface and decoded back.\n"
        "         The plugin line ends with format (the manifest's\n"
        "         \"havne_plugin\", 1 to 4) and, for a format 4 manifest,\n"
        "         protocol (\"uds\" or \"kwp2000\"); formats 1 to 3 have none.\n"
        "         match lists the variants a VIN's manufacturer code and\n"
        "         model year fall in: the choice stays yours. check also\n"
        "         names each variant's license, and says when it's\n"
        "         share-alike. wrap makes a signal file a plugin of one\n"
        "         variant; put adds a signal file as a variant, or puts it\n"
        "         in the place of the one of that id; drop takes a variant\n"
        "         out. Each writes a new packed plugin to --out and raises\n"
        "         its version; havne-cli keeps no store of plugins.\n"
        "         terms prints what a plugin that talks to a car asks you\n"
        "         to allow: Havne's lines, the publisher, the terms and the\n"
        "         plugin's full fingerprint. consent --give records that\n"
        "         you allow this version (the fingerprint terms printed),\n"
        "         after printing the terms again; --list, --withdraw and\n"
        "         --withdraw-file (a file's record) read and change the\n"
        "         record. The store is the app's\n"
        "         consent.json unless --consent-store names one. Havne\n"
        "         checks no signature: check a publisher's with your own\n"
        "         tool before you allow it.\n"
        "         together merges the profiles --together names, as\n"
        "         stream's --together reads them, and says what came of\n"
        "         it: a part line for each file, a module line for each\n"
        "         module, a totals line and a note line for each thing the\n"
        "         merge did; --out writes the merged set's text.\n");
}

// health's paragraph
void usage_health(FILE* to)
{
    std::fprintf(
        to,
        "health   writes a car's health as one scrubbed file, JSON or a\n"
        "         text for a person: the vehicle from its VIN (model year,\n"
        "         make, check digit; never the VIN), the inspection's\n"
        "         verdict, each ECU's readiness, trouble codes with their\n"
        "         titles, freeze frame, values since the codes were "
        "cleared\n"
        "         and identification by name only, then the profile's\n"
        "         ranked values. From a session it reads only (Services 01,\n"
        "         02, 03, 07, 09 and 0A, never a clear), parked or driving,\n"
        "         until every report it asks is in and the values have\n"
        "         come, or --seconds (30); from a recording, its replies\n"
        "         and values from --from to --to seconds. --baseline names\n"
        "         the vehicle's baseline recording, by its start and length,\n"
        "         never its folder. The file is checked for the car's\n"
        "         identity before it's written.\n");
}

void usage_operations_synopsis(FILE* to)
{
    std::fprintf(
        to,
        "       havne-cli dids <uri> <DID>... [--ecu <rx>] [--timeout <s>]\n"
        "       havne-cli monitors <uri> [--ecu <rx>] [--timeout <s>]\n"
        "       havne-cli dump <uri> --plugin <pkg> [--out <folder>] "
        "[--operation <id>]\n"
        "                      [--parked] [--yes]\n"
        "                      [--consent <fingerprint>]\n"
        "                      [--consent-store <path>]\n"
        "                      [--security-store <path>] [--vehicle <label>]\n"
        "       havne-cli dumps verify <file> [<file>...]\n"
        "       havne-cli flash <uri> --plugin <pkg> [--image <sha256>...]\n"
        "                      [--file <file> --image <sha256>]\n"
        "                      [--own-restore [<file>]]\n"
        "                      [<write options>]\n"
        "       havne-cli restore <uri> --plugin <pkg> (<copy> | --raw "
        "<file>)\n"
        "                      [--image <sha256>]\n"
        "                      [<write options>]\n"
        "       havne-cli recover <uri> --plugin <pkg> [--journal <name>]\n"
        "                      [<write options>]\n"
        "         write options: [--folder <folder>] [--operation <id>]\n"
        "                      [--parked] [--battery-support] [--yes]\n"
        "                      [--keep-codes] [--same-car]\n"
        "                      [--consent <fingerprint>] "
        "[--consent-store <path>]\n"
        "                      [--security-store <path>] [--vehicle "
        "<label>]\n");
}

void usage_sim_synopsis(FILE* to)
{
    std::fprintf(
        to, "       havne-cli sim <uri> --on <vcan> [--desk-bus] "
            "[--seconds S]\n"
            "                      [--log <file>]\n"
            "                      [--signals <file> | --plugin <pkg>]\n"
            "                      [--together <profiles> [--plugin <pkg>]...\n"
            "                      [--signals <file>]...]\n"
            "       havne-cli sim <uri> --elm327 pty|tcp:[<address>:]<port>\n"
            "                      [--seconds S]\n"
            "                      [--log <file>]\n"
            "                      [--signals <file> | --plugin <pkg>]\n"
            "                      [--together <profiles> [--plugin <pkg>]...\n"
            "                      [--signals <file>]...]\n");
}

void usage_operations_dump(FILE* to)
{
    std::fprintf(
        to,
        "dump     copies a module's memory by a plugin's dump plan\n"
        "         (--operation names it among several; a flash plan is\n"
        "         refused before connecting): read once, each block checked,\n"
        "         sealed as a .havnedump in --out (the backups folder\n"
        "         unless given) and read back. Once the\n"
        "         module talks, the run shows its confirmation lines (a\n"
        "         clear of trouble codes the run ends with among them) and\n"
        "         a terminal asks once; a script's word is --yes (the\n"
        "         lines). A plain dump warns of a vehicle not said parked\n"
        "         or moving, and of low voltage, and reads on; a\n"
        "         kernel-assisted dump is write-class: it needs --parked\n"
        "         and stops on a moving vehicle. Every module's codes are "
        "read\n"
        "         before and after, and a caused line names each one the\n"
        "         run set. A module where it set one is cleared, under\n"
        "         the dump's own word: every stored code and freeze frame\n"
        "         goes, those from before the run too, and the emissions\n"
        "         monitors start over; one with no caused code gets none.\n"
        "         Ctrl+C stops it after the\n"
        "         module's session is left, keeping nothing. Exit 4: it\n"
        "         ended without a copy, a no to the terminal's question\n"
        "         too.\n"
        "dumps    verify reads each copy whole and checks its checksums and\n"
        "         its name, one copy line each: the module, the ranges and\n"
        "         the image's SHA-256. Given two or more, a compare line\n"
        "         says whether they hold the same image from the same\n"
        "         addresses. Exit 3: a copy didn't verify.\n");
}

void usage_operations_flash(FILE* to)
{
    std::fprintf(
        to,
        "flash    writes a plugin's images into a module, every sector:\n"
        "         --image names each image by its SHA-256 (plugins check\n"
        "         lists them) and is optional for a plan with one image,\n"
        "         which the run names by its SHA-256; a mismatch asks\n"
        "         nothing of the module. --file writes your own file in\n"
        "         place of the images, to any flash plan: it holds the\n"
        "         plan's ranges end to end, --image is its SHA-256, and the\n"
        "         module's hardware must be one the plan lists.\n"
        "         A format 4 plan takes the file of the one memory map its\n"
        "         marks and size fit, and none or several refuse before\n"
        "         anything is sent.\n"
        "         Your own restore (a copy you made, or a file of your own)\n"
        "         is optional: --own-restore records it, and a flash\n"
        "         without it records none. --own-restore takes the next\n"
        "         word as that restore's raw file (the\n"
        "         plan's images end to end) unless the word starts\n"
        "         with -- or holds ://. Ctrl+C stops a flash only before\n"
        "         its first erase. Past it a Windows shutdown or sign-out\n"
        "         is refused; a closed console, a forced shutdown and\n"
        "         power loss still end it: recover the module. The one\n"
        "         question also covers a charger holding the power: a\n"
        "         script adds --battery-support, or the run warns.\n"
        "         The journal, and the copies restore takes, are in the\n"
        "         backups folder (the app's, or --folder).\n");
}

void usage_operations_recover(FILE* to)
{
    std::fprintf(
        to,
        "restore  writes a copy in the backups folder back, or with --raw a\n"
        "         file of the plan's ranges end to end, as flash --file does;\n"
        "         --image is its\n"
        "         SHA-256, needed for --raw (a copy's name holds its own).\n"
        "         A restore left part-written is recovered by the\n"
        "         same restore again.\n"
        "recover  writes again what a module left part-written needs, as\n"
        "         its journal in the backups folder names. Each car has its\n"
        "         own journal, named by its VIN, so a car finds only its\n"
        "         own (or one whose car's VIN wasn't read). While the VIN\n"
        "         is unread it waits for it; when no module answers it,\n"
        "         candidate lines list the module's journals and --journal\n"
        "         <name> recovers the one that is this car's (by its own\n"
        "         image or own restore, where the bootloader answers every\n"
        "         pinned id alike, or with --same-car once you compared the\n"
        "         journal shown with the module's label). Once the VIN is\n"
        "         read, a journal begun with it unread goes by its own ids\n"
        "         with --same-car, your word that this is the car the flash\n"
        "         began on. Without it a flash goes on only where the\n"
        "         module answers every id the plan lists, and a recover\n"
        "         only where the bootloader answers a pinned id alike;\n"
        "         else nothing is erased or written. A pinned id that\n"
        "         differs stops the run either way.\n"
        "         Exit 4: a write ended with nothing written; 5: the module\n"
        "         was left part-written: recover it before the vehicle is\n"
        "         driven.\n"
        "         Each ends by clearing trouble codes as a dump does,\n"
        "         under the write's own confirmation: each module where\n"
        "         the run set a code loses every stored code and freeze\n"
        "         frame, and its emissions monitors start over\n"
        "         (a plan with an ignition-off close sends its own\n"
        "         clear instead). --keep-codes sends no such clear and is\n"
        "         refused for a plan whose own close clears.\n"
        "         flash, restore and recover need a backups folder and\n"
        "         make it; every other session reads the journals only\n"
        "         where the settings folder's backups already is, and says\n"
        "         on standard error when no journal was checked. A journal\n"
        "         of an unfinished flash holds nothing: once the car's VIN\n"
        "         is in, each live session names its module and the recover\n"
        "         command on standard error.\n");
}

void usage_operations(FILE* to)
{
    usage_operations_dump(to);
    usage_operations_flash(to);
    usage_operations_recover(to);
}

void usage_dids(FILE* to)
{
    std::fprintf(
        to,
        "dids     reads 1 to 6 DIDs (hex, two bytes each) in one UDS 0x22\n"
        "         request to the module --ecu names (the first unless\n"
        "         given; one the URI does not name is opened as ?did=\n"
        "         does, profile uds-generic unless the URI has profile=;\n"
        "         a URI that can't name that ID is exit 2) and prints\n"
        "         one dids line: each DID the module\n"
        "         echoed with its record, in request order, the DIDs it\n"
        "         left out (not_echoed), a refusal's code and name, and the\n"
        "         time from the send to the answer in microseconds. An\n"
        "         ELM327 sends 7 bytes, so it reads 3 DIDs at most\n"
        "         (too_long). Reads only. Exit 1 unless the module answered\n"
        "         or refused.\n");
}

void usage_monitors(FILE* to)
{
    std::fprintf(
        to,
        "monitors reads a module's on-board monitor results (SAE J1979\n"
        "         Service 06, CAN form): which monitor IDs it lists (06 00,\n"
        "         06 20 and on), then each one's tests. One monitor line a\n"
        "         test: the MID, TID and unit-and-scaling ID, the raw value,\n"
        "         minimum and maximum, pass or fail by the limits (none when\n"
        "         the ID is unknown and signedness could change the answer),\n"
        "         and the scaled values with their unit when the ID is one\n"
        "         core's table holds (an unknown ID shows raw with its ID,\n"
        "         never a guess); then one monitors line: the outcome\n"
        "         (ok, or the first request's refusal or silence), how many\n"
        "         IDs were listed and read, and whether any reply was skipped\n"
        "         (partial) or tests were left out (truncated). --ecu names\n"
        "         the module (the first unless given); --timeout is seconds\n"
        "         (30). A read is many requests, so it is asked for and never\n"
        "         part of the connect. Reads only. An --ecu ID the URI\n"
        "         can't name is exit 2, a read the core refuses is exit\n"
        "         3, and any other read that did not run through is\n"
        "         exit 1.\n");
}

std::string usage_text()
{
    std::string text;
    FILE* f = std::tmpfile();
    if (f == nullptr) {
        return text;
    }
    usage(f);
    if (std::fflush(f) == 0 && std::fseek(f, 0, SEEK_SET) == 0) {
        for (int ch = std::fgetc(f); ch != EOF; ch = std::fgetc(f)) {
            text.push_back(static_cast<char>(ch));
        }
    }
    std::fclose(f);
    return text;
}

bool starts(const std::string& s, const std::string& prefix)
{
    return s.compare(0, prefix.size(), prefix) == 0;
}

} // namespace

bool usage_for(const std::string& command, FILE* to)
{
    const std::string text = usage_text();
    const std::string name = "havne-cli " + command;
    std::string out;
    bool in_synopsis = true;
    bool keep = false;
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        end = end == std::string::npos ? text.size() : end + 1;
        const std::string line = text.substr(at, end - at);
        at = end;
        if (line == "\n") {
            in_synopsis = false;
            keep = false;
            continue;
        }
        if (in_synopsis) {
            const bool head =
                line.size() > 7 + name.size() &&
                (starts(line, "usage: ") || starts(line, "       h"));
            if (head) {
                keep = starts(line.substr(7), name) &&
                       (line[7 + name.size()] == ' ' ||
                        line[7 + name.size()] == '\n');
            }
        } else if (!starts(line, "         ")) {
            keep =
                starts(line, command) && (line.size() == command.size() + 1 ||
                                          line[command.size()] == ' ');
        }
        if (keep) {
            out += line;
        }
    }
    if (out.empty()) {
        return false;
    }
    std::fputs(out.c_str(), to);
    return true;
}

static void usage_recordings_synopsis(FILE* to)
{
    std::fprintf(
        to,
        "       havne-cli view <recording>... [--signal <name>]... [--from S]\n"
        "                      [--to S] [--columns N] [--at S]\n"
        "                      [--span A:B]... [--align-on <what>]\n"
        "                      [--hysteresis H]\n"
        "                      [--stretches [pulls|cruises|all]\n"
        "                      [--stretch-level <key>=<value>]...\n"
        "                      [--role <role>=<name>]...\n"
        "                      [--pull-end lift|top-speed]\n"
        "                      [--units metric|imperial]]\n"
        "                      [--frames [--profile <name>]\n"
        "                      [--signals <file> | --plugin <pkg>]\n"
        "                      [--together <profiles> [--plugin <pkg>]...\n"
        "                      [--signals <file>]...]]\n"
        "       havne-cli info <recording> [--gap S] [--rate-drop X] "
        "[--settle S]\n"
        "                      [--conditions <file> [--profile <name>]]\n"
        "       havne-cli frames <recording> [--from S] [--to S]\n"
        "       havne-cli export <recording> <out>\n"
        "                      --format folder|csv|pcapng|asc\n"
        "                      [--from S] [--to S] [--raw]\n"
        "                      [--layout wide|long] [--rows sweep|<ms>]\n"
        "                      [--units metric|imperial] [--signal <name>]...\n"
        "       havne-cli export <recording> --format csv --estimate\n"
        "                      [--from S] [--to S] [--rows sweep|<ms>]\n"
        "                      [--units metric|imperial] [--signal <name>]...\n"
        "       havne-cli import candump <log> <folder> [--interface <name>]\n"
        "       havne-cli import csv <file> <folder> [--map <map.json> |\n"
        "                      --time-unit s|ms|us]\n"
        "       havne-cli import csv <file> --print-map [--time-unit "
        "s|ms|us]\n");
}

static void usage_view(FILE* to)
{
    std::fprintf(
        to,
        "view     reads recordings offline (the folders stream --record and\n"
        "         the app write): what each holds, then each signal's lowest,\n"
        "         highest, mean and count in N columns (100) from --from to\n"
        "         --to seconds (a sample exactly at the end is in the last\n"
        "         column), and for a recording after the first aligned\n"
        "         one its mean less the first's (delta); with --align-on,\n"
        "         columns of a second or more hold exactly their own time in\n"
        "         each recording, so a delta compares one stretch of the\n"
        "         axis in both; the plotted signals unless --signal names\n"
        "         them,\n"
        "         with --at the values in force then, and with --span\n"
        "         each signal's samples, first, last, lowest, highest and\n"
        "         mean from A to B seconds, both ends counted.\n"
        "         --stretches lists the pulls (throttle at 80 %% for 1 s\n"
        "         while speed rises and engine speed climbs 750 rpm, a lift\n"
        "         under 1.5 s kept inside; with no engine speed, 10 km/h\n"
        "         gained) and cruises (speed within 2 km/h and\n"
        "         throttle within 3 %% for 10 s, above 35 mph (56.33 km/h)),\n"
        "         each signal's role named on a roles line; pulls, cruises\n"
        "         or all after --stretches is its word, so a folder of that\n"
        "         name is given as ./all; --stretch-level\n"
        "         pull-throttle=, pull-load=, pull-hold=, pull-gap=,\n"
        "         pull-rise=, pull-gain=, cruise-hold=, cruise-speed-band=,\n"
        "         cruise-throttle-band= and cruise-floor= change them\n"
        "         (seconds, %%, rpm, speeds in --units),\n"
        "         --role throttle=, load=, speed= or rpm= names a\n"
        "         signal, and --pull-end says where a pull ends: lift, at\n"
        "         the throttle's lift, the limiter included (the default),\n"
        "         or top-speed, at speed's first sample at its highest.\n"
        "         --align-on puts\n"
        "         several on one axis, its zero at rise:<signal>:<level>\n"
        "         (reaching it after being --hysteresis below),\n"
        "         fall:<signal>:<level>, marker:<label>, utc (their\n"
        "         wall-clock starts), engine-start (the rpm signal\n"
        "         reaching 500 after being below 100): view <run>\n"
        "         <baseline> --align-on engine-start overlays a run on a\n"
        "         vehicle's baseline; or pull:<n>[,<n>...], the start of\n"
        "         each recording's nth pull as --stretches finds them, one\n"
        "         number for all or one for each: pull:3,1 lays the first's\n"
        "         third pull on the second's first.\n"
        "         --frames reads the values from frames.csv through a\n"
        "         profile's decode: --profile's, a --signals file's or a\n"
        "         --plugin variant's, else the recording's own signals.json\n"
        "         or the profile it was recorded under, so a raw recording\n"
        "         has values too.\n");
}

static void usage_recordings(FILE* to)
{
    std::fprintf(
        to,
        "info     checks a recording's frames offline: what it holds, then\n"
        "         each gap (no frame for over --gap seconds, 1, plus the\n"
        "         minimum sweep time a recording names), ID whose\n"
        "         interval passed --rate-drop times its median (10), ID first\n"
        "         seen over --settle seconds in (2), overflow, broken ISO-TP\n"
        "         sequence, link change and sleep, then a summary, which\n"
        "         gives gap_us as asked and min_sweep_us when the\n"
        "         recording names one.\n"
        "         --conditions judges a condition file over its frames, as\n"
        "         the session would have, an evaluated line for each event,\n"
        "         decoded as view --frames decodes them (--profile).\n"
        "frames   writes a recording's frames from --from to --to seconds\n"
        "         (both included) as it recorded them, a frame line each\n"
        "         with its host_us, nothing decoded, then an end line.\n"
        "export   writes a recording from --from to --to seconds to <out>\n"
        "         for another tool: pcapng, its frames for Wireshark, a\n"
        "         message an adapter delivered whole as the frames its ECU\n"
        "         sent, each marked made up; asc, the same frames as Vector's\n"
        "         ASCII trace, classic CAN only; csv, its values one row a\n"
        "         sample (time_s,signal,unit,value) after a comment line;\n"
        "         folder, a copy of the recording to send (name <out> by\n"
        "         its time, such as 20261106-142233: the source's name can\n"
        "         hold the vehicle's label), the caller's notes left out,\n"
        "         markers' labels kept as typed but for VIN-shaped\n"
        "         tokens, masked (masks.txt counts them). Scrubbed unless\n"
        "         --raw: identification replies and text signals left out,\n"
        "         then each file checked for the car's identity; a check that\n"
        "         finds any writes nothing. An imported log keeps its seed,\n"
        "         key and memory frames (27/67, 23/63, 36/76) even scrubbed:\n"
        "         only a capture cuts them, and export says so on stderr.\n"
        "         --estimate writes no file: the\n"
        "         wide CSV's rows and bytes, exact, at --rows' interval, or\n"
        "         for one row per sweep, every 100 ms and every 250 ms. An\n"
        "         interval that gives no fewer rows than every sweep (the\n"
        "         recording is slower than it) says so with\n"
        "         no_fewer_than_sweep, and export on stderr too; export's\n"
        "         --rows <ms> sizes the sweep first for it, a pass more.\n");
}

void usage(FILE* to)
{
    usage_stream_log_synopsis(to);
    std::fprintf(
        to,
        "       havne-cli play <uri> --to <vcan> [--count N] [--seconds S]\n"
        "       havne-cli clear <uri> --yes [--engine-running [--moving]]\n"
        "       havne-cli clear <uri> --uds [--ecu <rx>]... [--group <hex>]\n"
        "                      [--yes] [--engine-running [--moving]]\n"
        "       havne-cli enhanced-codes <uri> [--ecu <rx>] [--mask <hex>]\n"
        "                      [--timeout <s>]\n"
        "       havne-cli triage <uri> [--timeout <s>] [--text]\n"
        "                      [--plugin <pkg>]\n");
    usage_operations_synopsis(to);
    usage_sim_synopsis(to);
    usage_recordings_synopsis(to);
    std::fprintf(
        to,
        "       havne-cli health <uri> <out> --format json|text "
        "[--units metric|imperial]\n"
        "                      [--seconds S] [--signals <file> | --plugin "
        "<pkg>]\n"
        "                      [--baseline <recording>]\n"
        "       havne-cli health <recording> <out> --format json|text\n"
        "                      [--units metric|imperial] [--from S] [--to S]\n"
        "                      [--baseline <recording>]\n"
        "       havne-cli layout check <file> [--form phone|desktop]\n"
        "       havne-cli signals check <file>\n"
        "       havne-cli signals import obdb <file> --out <file> [--year Y]\n"
        "                      [--name N] [--url U] [--commit C] [--alone]\n"
        "                      [--plugin [--wmi <codes> [--years "
        "<from>-<to>]]]\n"
        "       havne-cli signals expr (--signals <file> | --plugin <pkg>\n"
        "                      [--variant <id>]) [--key <key>] [<expr>\n"
        "                      [--value <name>=<n>[@<age s>]]...]\n"
        "       havne-cli conditions check <file> [--signals <file> |\n"
        "                      --profile <name> | --plugin <pkg> "
        "[--variant <id>]]\n");
    usage_plugins_synopsis(to);
    std::fprintf(to, "       havne-cli devices\n"
                     "       havne-cli vin <VIN>\n"
                     "       havne-cli dtc <code>\n"
                     "       havne-cli --version | --help | <command> --help\n"
                     "\n");
    usage_stream(to);
    usage_log(to);
    std::fprintf(
        to,
        "play     (Linux) writes a session's frames to a virtual CAN "
        "interface\n"
        "         as they arrive: mock://demo drives the simulated car on it.\n"
        "sim      (Linux) answers OBD-II requests on a virtual CAN interface\n"
        "         as an engine ECU: the simulated car's, "
        "mock://sim[?values=drive|\n"
        "         canned][&modules=2][&vin=<VIN>][&faults=silent:<n>,...], or "
        "a\n"
        "         recording's, replay://<absolute path>[?loop=1][&from=S]\n"
        "         [&to=S][&vin=<VIN>][&faults=...]; from and to in view's\n"
        "         seconds. modules=2 adds a second module on 0x7E1/0x7E9\n"
        "         with Service 22 DIDs D100, D101 and D102. faults: silent,\n"
        "         late, pending (7F xx 78, then the reply), bad_sequence,\n"
        "         stalled, each every <n>th reply; relock, sessionlost,\n"
        "         sessionrefused, and the counts entryunanswered,\n"
        "         seeddelay and busyrepeat (the first <n>): docs/\n"
        "         addresses.md.\n"
        "         --desk-bus answers on a real CAN controller too (up, not\n"
        "         listen-only), only on a desk bus with no car. Ends at\n"
        "         Ctrl+C, after S seconds, or once another node sends on\n"
        "         its reply ID (0x7E8, or 0x7E9 with modules=2).\n"
        "         --elm327 serves the same car, on every platform, as an\n"
        "         ELM327 adapter on a TCP port, as a WiFi adapter does: on\n"
        "         127.0.0.1 unless an address is named (one the LAN can\n"
        "         reach is your choice), port 0 for one the system picks.\n"
        "         elm327://127.0.0.1:<port> connects Havne to it; so do\n"
        "         python-OBD and other ELM327 apps. --elm327 pty (Linux\n"
        "         and macOS) serves a pseudo-terminal instead, for a tool\n"
        "         that takes only a serial port: the elm327 line's\n"
        "         \"listen\" is the slave's path (/dev/pts/3), which is the\n"
        "         tool's port. Ends at Ctrl+C or after S seconds.\n"
        "         --log <file> writes every request and reply to a file as\n"
        "         JSON lines (the file is emptied first), each with its\n"
        "         microseconds since the sim began, CAN ID and bytes, and\n"
        "         with --on the tester's Flow Control frames; a line has\n"
        "         \"check\" where the tester broke a rule: docs/\n"
        "         simulator.md.\n"
        "clear    clears each ECU's trouble codes, freeze frame and\n"
        "         readiness through core's gate: every ECU's report is "
        "written\n"
        "         first, then each ECU is cleared at that report, by its own\n"
        "         ID, only at 0 rpm unless --engine-running gives your word\n"
        "         (then only at 0 km/h unless --moving does too), and read\n"
        "         again. --yes is your word that the codes may go. On a\n"
        "         car before CAN (?protocol=) one 04 reaches every module,\n"
        "         one the URI doesn't name too: it goes only when every\n"
        "         module that answered is cleared with it.\n"
        "         --uds clears each module's own codes by UDS 14 instead,\n"
        "         every module read unless --ecu names some, every code\n"
        "         unless --group names a group or one code: its freeze\n"
        "         frames and snapshots go and its readiness monitors\n"
        "         start over. Each module's enhanced_codes line comes\n"
        "         first, then the confirmation on stderr, which asks yes\n"
        "         on a terminal and needs --yes elsewhere.\n"
        "enhanced-codes\n"
        "         reads each module's own trouble codes through UDS service\n"
        "         0x19 (19 01, then 19 02 under --mask, 01 to FF, 0xAF unless\n"
        "         given),\n"
        "         one line a module as its read ends: the code, its title\n"
        "         where the generic table has one, its state (active or not\n"
        "         now), its class (stored, pending, history), the warning\n"
        "         lamp and the emissions lists that hold the same code. A\n"
        "         module that answered nothing says no_response. --ecu\n"
        "         names one module by its reply ID, even one the URI does\n"
        "         not name (opened as ?did= does, profile uds-generic\n"
        "         unless the URI has profile=); a URI that can't name\n"
        "         that ID is exit 2, and an ID nothing answers at says\n"
        "         no_response. --timeout is seconds a module, and a\n"
        "         module still reading (it answered pending, or its own\n"
        "         timeout hasn't ended) gets up to 60 s more. Exit 1, with\n"
        "         a line on stderr, when a module was not reached. The end\n"
        "         line names the modules that answered, the silent ones and\n"
        "         the ones not reached, by address.\n"
        "triage   tells whether each module is alive, as after another\n"
        "         tool's failed flash: reads only (identification, the\n"
        "         emissions reads, UDS 19, and one tester present 3E 00 to\n"
        "         a module none of them answered; no session change, no\n"
        "         clear, no write). One triage line a module: its state\n"
        "         (answering; bootloader, when it answers no default read\n"
        "         but the tester present or the session request, refuses\n"
        "         for its session, or refuses while peers hold U0100;\n"
        "         refusing; unprobed; not_answering), the reasons, its ids\n"
        "         and its codes. --text writes the same as a text to share\n"
        "         in a support thread, alone on standard output, never the\n"
        "         VIN or a serial. --timeout is seconds a wait (10).\n"
        "         --plugin loads a plugin, whose \"expected\" modules each\n"
        "         get a triage_gap line (\"expected at 0x7E9, silent\") when\n"
        "         they are not asked or don't answer; the URI's profile=\n"
        "         names one of its variants.\n");
    usage_dids(to);
    usage_monitors(to);
    usage_operations(to);
    usage_view(to);
    usage_recordings(to);
    usage_health(to);
    std::fprintf(
        to,
        "import   reads a candump -L log (one bus: --interface names it\n"
        "         when the log has several) into a recording's folder that\n"
        "         view --frames, info and replay:// read. import csv reads\n"
        "         a logger's CSV by its column map (--map: the time column\n"
        "         and each signal's column, name and unit) into a\n"
        "         recording's folder that view and info read; with no map\n"
        "         it guesses one from the header (a column named as a\n"
        "         time, of whole numbers and no unit, reads as ms;\n"
        "         --time-unit gives another, or a unit where it has none),\n"
        "         and --print-map prints that guess alone, to edit and\n"
        "         pass.\n"
        "signals  check reads a signal file as a session would: what it\n"
        "         holds, each unit that never converts, or why it's "
        "refused.\n"
        "         import obdb converts an OBDb signal set to a signal file at\n"
        "         --out, saying field by field what differs and what's left\n"
        "         out; --year takes the commands for that model year, --name,\n"
        "         --url and --commit go in the file, and --alone leaves\n"
        "         obd2 out of it. --plugin writes it as a plugin instead,\n"
        "         its variant my<year> with --year, else a variant for\n"
        "         each run of model years that takes other commands,\n"
        "         my<first>-<last> with those years (base when no\n"
        "         year differs; past 32 refused); --wmi and --years\n"
        "         give it a match, never taken from a VIN.\n"
        "         expr reads <expr> as a computed signal's expression in\n"
        "         that file, or in a plugin's variant: what it reads and\n"
        "         the file format it needs, or the character it is refused\n"
        "         at and why. --key names the signal it is for, so an edit\n"
        "         that would read itself is caught. --value gives a signal\n"
        "         a value, by the name an expression reads it by, with its\n"
        "         age in seconds after an @: the expression is then worked\n"
        "         out from them as a session would. With no <expr> it\n"
        "         lists those names. A computed signal's key is an\n"
        "         expression too, one level deeper than the signal: one at\n"
        "         the chain's bound is given by its own text, with --key.\n"
        "         An expression that starts with -- goes in parentheses.\n"
        "conditions  check reads a condition file as a session would:\n"
        "         each condition it holds, or why it's refused. With\n"
        "         --signals, --profile or --plugin it also says which\n"
        "         signal each term reads in that signal file's, profile's\n"
        "         or plugin variant's set (--variant names one of\n"
        "         several), and which conditions can't be judged there and\n"
        "         why.\n");
    usage_plugins(to);
    std::fprintf(
        to,
        "devices  lists the serial ports, J2534 adapters and CAN interfaces a\n"
        "         URI can name.\n"
        "vin      decodes a VIN on this machine: its model year, make and\n"
        "         check digit (49 CFR 565, NHTSA vPIC's manufacturer codes).\n"
        "dtc      names a trouble code (P0301): SAE J2012's title for a\n"
        "         generic powertrain or network code.\n"
        "\n"
        "Ctrl+C or SIGTERM stops an export, an import or a health report\n"
        "from a recording and removes what it had made. A second one ends\n"
        "the process at once and can leave a file or folder named\n"
        "<out>.partial-<pid>-<n> beside <out>: it holds nothing the run\n"
        "needs, so delete it once no havne-cli is still writing there.\n"
        "\n"
        "A flash, restore or recovery is stopped by Ctrl+C, a terminate\n"
        "signal or a Windows shutdown or sign-out only before its first\n"
        "erase; past it each is held or refused until the write ends. A\n"
        "closed console window or terminal tab, a shutdown forced from\n"
        "Windows' own screen and lost power still end a write: recover\n"
        "the module.\n"
        "\n"
        "Exit: 0 the stream ended, 1 the CLI or its recording failed, 2 "
        "usage,\n"
        "      3 the connect, a recording's open or its check failed, or a\n"
        "        signal file, condition file, expression or OBDb set was\n"
        "        refused.\n");
}

} // namespace cmd
