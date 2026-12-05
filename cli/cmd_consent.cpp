// File/layer: cli/cmd_consent.cpp | havne-cli, plugins terms and plugins
//             consent (ADR-0066's appendix of 2026-11-23)
// Testing: HARNESS: CliConsentTest (tests/cli_consent.py), CliUsageTest
//          (ctest)
//
// What a person reads before consenting, and the consent store's words:
// `plugins terms <pkg> [--json]` prints Havne's lines, the publisher block,
// the terms and the full fingerprint; `plugins consent <pkg> --give <fp>`
// prints them again, then records the consent; `plugins consent --list`
// and `--withdraw <id> [<fp>]` read and change the store. A run (stream,
// log) whose plugin talks to a car on ELM327 or J2534 finds its record
// before create and applies it between create and start. The store is --consent-store's, or the
// app's consent.json (settings_home.h). Public headers only.

#include "consent_lines.h"
#include "operation_run.h"
#include "settings_home.h"

#include "commands.h"
#include "profile_source.h"
#include "session_lines.h"
#include "common.h"

#include "ecuio/plugin.h"

#include <cstdio>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>
#include <system_error>

namespace cmd {

namespace {

constexpr const char* kStoreOption = "--consent-store";

// The store's path: the option's, or the app's consent.json; "" with words
// on standard error when no folder is known
std::string store_path(const char* named)
{
    if (named != nullptr) {
        return named;
    }
    const std::string path = cli::settings_file("consent.json");
    if (path.empty()) {
        std::fprintf(stderr, "havne-cli: no settings folder is known: name "
                             "the store with --consent-store\n");
    }
    return path;
}

// The default store's folder, made when it isn't there (the app makes it
// at its first run)
void make_home(const char* named)
{
    if (named == nullptr) {
        std::error_code ec;
        std::filesystem::create_directories(
            std::filesystem::u8path(cli::settings_home()), ec);
    }
}

void print_text(const std::string& text)
{
    std::fwrite(text.data(), 1, text.size(), stdout);
}

// The package loaded and its facts; false with words on standard error
bool load_facts(const char* package, ecuio_plugin_t** p, cli::ConsentFacts* f)
{
    std::string why;
    if (load_package(package, p, &why) != ECUIO_OK) {
        std::fprintf(stderr, "havne-cli: %s\n", why.c_str());
        return false;
    }
    if (!cli::consent_facts(*p, f)) {
        std::fprintf(stderr, "havne-cli: %s\n", ecuio_last_error_detail());
        return false;
    }
    return true;
}

int run_plugins_terms(const char* package, bool json)
{
    ecuio_plugin_t* p = nullptr;
    cli::ConsentFacts f;
    if (!load_facts(package, &p, &f)) {
        ecuio_plugin_free(p);
        return kExitConnect;
    }
    int code = kExitOk;
    if (json) {
        Output out;
        write_start(out);
        BigLine b(cli::terms_line_bytes(f));
        cli::terms_line(b.line, 0, f);
        write_line(out, b.line);
        code = ended(out, kExitOk);
    } else if (!f.has_publisher) {
        print_text(std::string(cli::kNoPublisher) + "\n");
    } else {
        print_text(cli::terms_text(f, package, nullptr));
    }
    ecuio_plugin_free(p);
    std::fflush(stdout);
    return code;
}

// --give's fingerprint against the plugin's: 0 to go on, else exit 2 with
// the words' refusal
int check_given(const cli::ConsentFacts& f, const char* given,
                const char* package)
{
    uint8_t typed[32] = {};
    if (!cli::parse_fingerprint(given, typed)) {
        std::fprintf(stderr, "havne-cli: --give takes the 64-digit "
                             "fingerprint `plugins terms` prints.\n");
        return kExitUsage;
    }
    if (std::memcmp(typed, f.fingerprint, sizeof typed) != 0) {
        std::fprintf(stderr,
                     "havne-cli: --give does not match this plugin (its "
                     "fingerprint begins %s). Run: havne-cli plugins terms "
                     "%s\n",
                     cli::hex_text(f.fingerprint, 8).c_str(), package);
        return kExitUsage;
    }
    return 0;
}

int run_plugins_give(const char* package, const char* given, const char* named)
{
    ecuio_plugin_t* p = nullptr;
    cli::ConsentFacts f;
    if (!load_facts(package, &p, &f)) {
        ecuio_plugin_free(p);
        return kExitConnect;
    }
    int code = 0;
    if (!f.has_publisher) {
        std::fprintf(stderr, "havne-cli: %s, and takes no consent\n",
                     cli::kNoPublisher);
        code = kExitUsage;
    }
    code = code != 0 ? code : check_given(f, given, package);
    const std::string path = code != 0 ? "" : store_path(named);
    if (code == 0 && path.empty()) {
        code = kExitUsage;
    }
    if (code != 0) {
        ecuio_plugin_free(p);
        return code;
    }
    print_text(cli::terms_text(f, package, named));
    std::fflush(stdout);
    make_home(named);
    ecuio_consent_store_t* store = nullptr;
    ecuio_status_t st = ecuio_consent_store_open(path.c_str(), &store);
    if (st == ECUIO_OK) {
        st = ecuio_consent_store_give(
            store, p, static_cast<uint64_t>(std::time(nullptr)));
    }
    if (st != ECUIO_OK) {
        std::fprintf(stderr, "havne-cli: the consent wasn't given: %s\n",
                     ecuio_last_error_detail());
        code = kExitConnect;
    } else {
        print_text("\nAllowed: " + std::string(f.info.id) + " " +
                   f.info.version + ", fingerprint " +
                   cli::hex_text(f.fingerprint, 32) + "\n");
    }
    ecuio_consent_store_close(store);
    ecuio_plugin_free(p);
    std::fflush(stdout);
    return code;
}

// The store opened for --list and --withdraw: start, and an error line
// with exit 3 when it can't be
int open_listed(Output& out, const char* named, ecuio_consent_store_t** store)
{
    const std::string path = store_path(named);
    if (path.empty()) {
        return kExitUsage;
    }
    write_start(out);
    const ecuio_status_t st = ecuio_consent_store_open(path.c_str(), store);
    if (st != ECUIO_OK) {
        write_error(out, st, ecuio_last_error_detail());
        return ended(out, kExitConnect);
    }
    return 0;
}

int run_plugins_list_consents(const char* named)
{
    Output out;
    ecuio_consent_store_t* store = nullptr;
    const int opened = open_listed(out, named, &store);
    if (opened != 0) {
        return opened;
    }
    uint32_t count = 0;
    (void)ecuio_consent_store_count(store, &count);
    for (uint32_t i = 0; i < count; ++i) {
        ecuio_consent_record_t r{};
        r.struct_size = sizeof r;
        if (ecuio_consent_store_get(store, i, &r) != ECUIO_OK) {
            continue;
        }
        BigLine b(2048);
        cli::consent_line(b.line, r);
        write_line(out, b.line);
    }
    ecuio_consent_store_close(store);
    return ended(out, kExitOk);
}

int run_plugins_withdraw(const char* id, const char* fingerprint,
                         const char* named)
{
    uint8_t print[32] = {};
    if (id == nullptr && fingerprint == nullptr) {
        return kExitUsage;
    }
    if (fingerprint != nullptr && !cli::parse_fingerprint(fingerprint, print)) {
        std::fprintf(stderr, "havne-cli: --withdraw takes a plugin id and "
                             "optionally its 64-digit fingerprint\n");
        return kExitUsage;
    }
    Output out;
    ecuio_consent_store_t* store = nullptr;
    make_home(named);
    const int opened = open_listed(out, named, &store);
    if (opened != 0) {
        return opened;
    }
    const ecuio_status_t st = ecuio_consent_store_withdraw(
        store, id, fingerprint != nullptr ? print : nullptr);
    int code = kExitOk;
    if (st != ECUIO_OK) {
        write_error(out, st, ecuio_last_error_detail());
        code = kExitConnect;
    } else {
        BigLine b(1024);
        b.line.raw("{\"type\":\"withdrawn\"");
        b.line.key("id");
        if (id != nullptr) {
            b.line.string(id, std::strlen(id));
        } else {
            b.line.string("", 0);
        }
        b.line.key("fingerprint");
        if (fingerprint != nullptr) {
            const std::string hex = cli::hex_text(print, 32);
            b.line.string(hex.data(), hex.size());
        } else {
            b.line.raw("null");
        }
        b.line.ch('}');
        write_line(out, b.line);
    }
    ecuio_consent_store_close(store);
    return ended(out, code);
}

// What `plugins consent` was asked
struct ConsentArgs {
    const char* package = nullptr;
    const char* give = nullptr;
    const char* store = nullptr;
    const char* withdraw = nullptr;
    const char* withdraw_print = nullptr;
    const char* withdraw_file = nullptr;
    bool list = false;
};

// argv from 3 into a; false for a form `plugins consent` doesn't take
bool parse_consent(int argc, char** argv, ConsentArgs* a)
{
    for (int i = 3; i < argc; ++i) {
        const std::string w = argv[i];
        const bool value = i + 1 < argc && argv[i + 1][0] != '\0';
        if (w == "--give" && value && a->give == nullptr) {
            a->give = argv[++i];
        } else if (w == kStoreOption && value && a->store == nullptr) {
            a->store = argv[++i];
        } else if (w == "--list" && !a->list) {
            a->list = true;
        } else if (w == "--withdraw" && value && a->withdraw == nullptr) {
            a->withdraw = argv[++i];
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                a->withdraw_print = argv[++i];
            }
        } else if (w == "--withdraw-file" && value &&
                   a->withdraw_file == nullptr) {
            a->withdraw_file = argv[++i];
        } else if (w.rfind("--", 0) != 0 && a->package == nullptr && i == 3) {
            a->package = argv[i];
        } else {
            return false;
        }
    }
    const int forms = (a->give != nullptr) + a->list +
                      (a->withdraw != nullptr) + (a->withdraw_file != nullptr);
    return forms == 1 && (a->give != nullptr) == (a->package != nullptr);
}

// The store a run's check found its record in, open until the apply
ecuio_consent_store_t* g_found_store = nullptr;
uint8_t g_found_print[32] = {};
uint64_t g_found_utc = 0;

// Only core tells a SocketCAN link's vcan from a car's CAN, at create
struct JudgedAfterCreate {
    bool armed = false;
    cli::ConsentFacts facts;
    const char* package = nullptr;
    const char* named = nullptr;
};
JudgedAfterCreate g_after_create;
int g_refused_exit = -1;
const char* g_store_named = nullptr;
const char* g_consent_typed = nullptr;
const char* g_consent_package = nullptr;

bool starts(const char* uri, const char* scheme)
{
    return uri != nullptr &&
           std::strncmp(uri, scheme, std::strlen(scheme)) == 0;
}

bool typed_matches(const cli::ConsentFacts& f)
{
    const std::string print = cli::hex_text(f.fingerprint, 32);
    for (size_t i = 0; g_consent_typed[i] != '\0'; ++i) {
        const char c = g_consent_typed[i];
        const char lower = c >= 'A' && c <= 'F' ? static_cast<char>(c + 32) : c;
        if (lower != print[i]) {
            return false;
        }
    }
    return true;
}

int ask_consent(const cli::ConsentFacts& f, const std::string& words,
                bool asked_before)
{
    const std::string print = cli::hex_text(f.fingerprint, 32);
    if (g_consent_typed != nullptr) {
        if (typed_matches(f)) {
            return -1;
        }
        std::fprintf(stderr,
                     "havne-cli: --consent does not match this plugin (its "
                     "fingerprint begins %s)\n",
                     print.substr(0, 16).c_str());
        return kExitUsage;
    }
    if (!stdin_is_terminal()) {
        std::fwrite(words.data(), 1, words.size(), stderr);
        std::fprintf(stderr, "  Or allow it in this run:  add --consent %s\n",
                     print.substr(0, 16).c_str());
        return kExitUsage;
    }
    if (asked_before) {
        std::fwrite(words.data(), 1, words.size(), stderr);
    }
    const std::string terms =
        cli::terms_text(f, g_consent_package, g_store_named);
    std::fwrite(terms.data(), 1, terms.size(), stderr);
    const std::string asked = std::string("Allow ") + f.info.name + " " +
                              f.info.version + "? Type yes: ";
    return said_yes(asked.c_str()) ? -1 : kExitUsage;
}

int give_now(const cli::ConsentFacts& f, ecuio_consent_store_t* store)
{
    const uint64_t now = static_cast<uint64_t>(std::time(nullptr));
    make_home(g_store_named);
    if (ecuio_consent_store_give(store, g_plugin, now) != ECUIO_OK) {
        std::fprintf(stderr, "havne-cli: the consent wasn't given: %s\n",
                     ecuio_last_error_detail());
        ecuio_consent_store_close(store);
        return kExitConnect;
    }
    std::fprintf(stderr, "havne-cli: allowed %s %s, fingerprint %s\n",
                 f.info.id, f.info.version,
                 cli::hex_text(f.fingerprint, 32).c_str());
    g_found_store = store;
    std::memcpy(g_found_print, f.fingerprint, sizeof g_found_print);
    g_found_utc = now;
    return -1;
}

int find_or_refuse(const cli::ConsentFacts& f, const char* package,
                   const char* named)
{
    const std::string path = store_path(named);
    if (path.empty()) {
        return kExitUsage;
    }
    ecuio_consent_store_t* store = nullptr;
    if (ecuio_consent_store_open(path.c_str(), &store) != ECUIO_OK) {
        std::fprintf(stderr, "havne-cli: the consent store doesn't read: %s\n",
                     ecuio_last_error_detail());
        return kExitConnect;
    }
    ecuio_consent_record_t r{};
    r.struct_size = sizeof r;
    const bool found =
        ecuio_consent_store_find(store, f.fingerprint, &r) == ECUIO_OK;
    uint32_t why = 0;
    const bool judged =
        found && ecuio_consent_again(&r, f.set, &why) == ECUIO_OK;
    const bool again = judged && why != 0;
    if (judged && !again) {
        g_found_store = store;
        std::memcpy(g_found_print, f.fingerprint, sizeof g_found_print);
        g_found_utc = r.given_utc;
        return -1;
    }
    ecuio_consent_record_t before{};
    before.struct_size = sizeof before;
    const bool changed = !again && ecuio_consent_store_latest(
                                       store, f.info.id, &before) == ECUIO_OK;
    g_consent_package = package;
    const int asked = ask_consent(
        f,
        again     ? cli::again_text(f, why, package, named)
        : changed ? cli::version_change_text(f, before, package, named)
                  : cli::refusal_text(f, package, named),
        again || changed);
    if (asked >= 0) {
        ecuio_consent_store_close(store);
        return asked;
    }
    return give_now(f, store);
}

} // namespace

SessionConsent g_session_consent;

int need_consent(const char* uri, const char* package, const char* named)
{
    g_store_named = named;
    cli::ConsentFacts f;
    const bool after_create = starts(uri, "socketcan://");
    if (g_plugin == nullptr || !(after_create || starts(uri, "elm327://") ||
                                 starts(uri, "j2534://"))) {
        return -1;
    }
    if (!cli::consent_facts(g_plugin, &f)) {
        std::fprintf(stderr,
                     "havne-cli: the plugin's consent facts don't "
                     "read: %s\n",
                     ecuio_last_error_detail());
        return kExitConnect;
    }
    if (f.set == 0 || !f.has_publisher) {
        return -1;
    }
    if (after_create) {
        g_after_create = {true, f, package, named};
        return -1;
    }
    return find_or_refuse(f, package, named);
}

int consent_refused_exit()
{
    return g_refused_exit;
}

namespace {

bool typed_form(const char* text)
{
    const size_t n = std::strlen(text);
    if (n < 8 || n > 64) {
        return false;
    }
    for (size_t i = 0; i < n; ++i) {
        const char c = text[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
              (c >= 'A' && c <= 'F'))) {
            return false;
        }
    }
    return true;
}

} // namespace

bool take_consent_store(int& argc, char** argv, const char** store)
{
    *store = nullptr;
    for (int i = 2; i < argc;) {
        const bool named = std::strcmp(argv[i], kStoreOption) == 0;
        const bool typed = std::strcmp(argv[i], "--consent") == 0;
        if (!named && !typed) {
            ++i;
            continue;
        }
        const char* value = i + 1 < argc ? argv[i + 1] : nullptr;
        if (named &&
            (*store != nullptr || value == nullptr || value[0] == '\0')) {
            std::fprintf(stderr, "havne-cli: --consent-store takes one file\n");
            return false;
        }
        if (typed && (g_consent_typed != nullptr || value == nullptr ||
                      !typed_form(value))) {
            std::fprintf(stderr,
                         "havne-cli: --consent takes the fingerprint "
                         "`plugins terms` prints, or its first 8 or more "
                         "digits, once\n");
            return false;
        }
        (named ? *store : g_consent_typed) = value;
        for (int k = i; k + 2 < argc; ++k) {
            argv[k] = argv[k + 2];
        }
        argc -= 2;
    }
    return true;
}

namespace {

// Each declaring part's record found in the store is applied; a part with
// none stays inert, with one stderr line
ecuio_status_t apply_declared(ecuio_session_t* session)
{
    uint32_t count = 0;
    if (ecuio_session_declared_prints(session, nullptr, 0, &count) !=
            ECUIO_OK ||
        count == 0) {
        return ECUIO_OK;
    }
    std::vector<ecuio_declared_print_t> prints(count);
    if (ecuio_session_declared_prints(session, prints.data(), count, &count) !=
        ECUIO_OK) {
        return ECUIO_OK;
    }
    const std::string path = store_path(g_store_named);
    ecuio_consent_store_t* store = nullptr;
    if (path.empty() ||
        ecuio_consent_store_open(path.c_str(), &store) != ECUIO_OK) {
        return ECUIO_OK;
    }
    ecuio_status_t st = ECUIO_OK;
    for (uint32_t i = 0; i < count && st == ECUIO_OK; ++i) {
        ecuio_consent_record_t r{};
        r.struct_size = sizeof r;
        if (ecuio_consent_store_find(store, prints[i].fingerprint, &r) !=
            ECUIO_OK) {
            std::fprintf(stderr,
                         "havne-cli: no consent to the part that declares "
                         "a session for module 0x%X (fingerprint %s): it "
                         "reads in the default session\n",
                         unsigned{prints[i].rx_id},
                         cli::hex_text(prints[i].fingerprint, 32).c_str());
            continue;
        }
        st = ecuio_session_apply_consent(session, store, prints[i].fingerprint);
    }
    ecuio_consent_store_close(store);
    return st;
}

} // namespace

ecuio_status_t create_consented(Output& out, const char* uri,
                                ecuio_session_t** session, std::string* detail,
                                bool start_first, const JournalHold& hold)
{
    ecuio_status_t st =
        create_within(out, uri, session, detail, start_first, hold);
    uint32_t wants = 0;
    if (st == ECUIO_OK && g_after_create.armed &&
        ecuio_session_wants_consent(*session, &wants) == ECUIO_OK &&
        wants == 1) {
        g_refused_exit = find_or_refuse(
            g_after_create.facts, g_after_create.package, g_after_create.named);
        if (g_refused_exit >= 0) {
            ecuio_session_destroy(*session);
            *session = nullptr;
            *detail = "no consent applied";
            return ECUIO_ERR_CONSENT_REQUIRED;
        }
    }
    if (st != ECUIO_OK) {
        return st;
    }
    if (g_found_store != nullptr) {
        st =
            ecuio_session_apply_consent(*session, g_found_store, g_found_print);
        ecuio_consent_store_close(g_found_store);
        g_found_store = nullptr;
    }
    if (st == ECUIO_OK) {
        st = apply_declared(*session);
    }
    if (st != ECUIO_OK) {
        *detail = ecuio_last_error_detail();
        ecuio_session_destroy(*session);
        *session = nullptr;
        return st;
    }
    if (g_found_utc != 0) {
        g_session_consent.applied = true;
        std::memcpy(g_session_consent.fingerprint, g_found_print,
                    sizeof g_found_print);
        g_session_consent.given_utc = g_found_utc;
    }
    return st;
}

// plugins terms <pkg> [--json]
int plugins_terms(int argc, char** argv)
{
    const bool json = argc == 5 && std::string(argv[4]) == "--json";
    if (argc != 4 && !json) {
        std::fprintf(stderr, "havne-cli: plugins terms takes <pkg> [--json]\n");
        usage(stderr);
        return kExitUsage;
    }
    return run_plugins_terms(argv[3], json);
}

// plugins consent <pkg> --give <fingerprint>, --list, --withdraw <id>
// [<fingerprint>] or --withdraw-file <fingerprint>, each with [--consent-store <path>]
int plugins_consent(int argc, char** argv)
{
    ConsentArgs a;
    if (!parse_consent(argc, argv, &a)) {
        std::fprintf(stderr,
                     "havne-cli: plugins consent takes <pkg> --give "
                     "<fingerprint>, --list, --withdraw <id> "
                     "[<fingerprint>], or --withdraw-file <fingerprint>, each "
                     "with [--consent-store <path>]\n");
        usage(stderr);
        return kExitUsage;
    }
    if (a.give != nullptr) {
        return run_plugins_give(a.package, a.give, a.store);
    }
    if (a.list) {
        return run_plugins_list_consents(a.store);
    }
    return a.withdraw_file != nullptr
               ? run_plugins_withdraw(nullptr, a.withdraw_file, a.store)
               : run_plugins_withdraw(a.withdraw, a.withdraw_print, a.store);
}

} // namespace cmd
