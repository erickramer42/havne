#include "dump_lines.h"
#include "operation_run.h"
#include "settings_home.h"
#include "value_options.h"
#include "write_lines.h"

#include "commands.h"
#include "profile_source.h"
#include "session_lines.h"
#include "common.h"

#include "ecuio/core.h"
#include "ecuio/operation.h"
#include "ecuio/plugin.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace cmd {

namespace {

enum class Option { other, taken, refused };

constexpr cli::ValueOption<WriteArgs> kWriteOptions[] = {
    {"--plugin", "--plugin takes one package", &WriteArgs::plugin},
    {"--operation", "--operation takes one plan's id", &WriteArgs::operation},
    {"--folder", "--folder takes one folder", &WriteArgs::folder},
    {"--raw", "--raw takes one file", &WriteArgs::raw},
    {"--file", "--file takes one file", &WriteArgs::file},
    {"--journal", "--journal takes one candidate journal's name",
     &WriteArgs::journal},
    {"--security-store", "--security-store takes one file",
     &WriteArgs::security_store},
    {"--vehicle", "--vehicle takes one label", &WriteArgs::vehicle},
};

constexpr size_t kImageFileMost = 64u * 1024u * 1024u;

const char* command_word(cli::WriteKind k)
{
    return k == cli::WriteKind::recover ? "recover"
           : k == cli::WriteKind::restore || k == cli::WriteKind::restore_raw
               ? "restore"
               : "flash";
}

Option value_option(int argc, char** argv, int* i, WriteArgs* a)
{
    const auto* o = cli::find_value_option(kWriteOptions, argv[*i]);
    if (o == nullptr) {
        return Option::other;
    }
    if (!cli::value_free(*o, a, argc, argv, *i)) {
        dump_usage(o->words);
        return Option::refused;
    }
    a->*(o->field) = argv[++*i];
    return Option::taken;
}

Option flag_option(const char* w, WriteArgs* a)
{
    bool* to = std::strcmp(w, "--parked") == 0            ? &a->parked
               : std::strcmp(w, "--battery-support") == 0 ? &a->battery
               : std::strcmp(w, "--yes") == 0             ? &a->yes
               : std::strcmp(w, "--clear-caused") == 0    ? &a->clear_caused
               : std::strcmp(w, "--keep-codes") == 0      ? &a->keep_codes
               : std::strcmp(w, "--same-car") == 0        ? &a->same_car
                                                          : nullptr;
    if (to == nullptr) {
        return Option::other;
    }
    if (*to) {
        std::fprintf(stderr, "havne-cli: %s is given once\n", w);
        return Option::refused;
    }
    *to = true;
    return Option::taken;
}

Option image_option(int argc, char** argv, int* i, WriteArgs* a)
{
    const char* w = argv[*i];
    if (std::strcmp(w, "--own-restore") == 0) {
        if (a->own) {
            dump_usage("--own-restore is given once");
            return Option::refused;
        }
        a->own = true;
        const char* next = *i + 1 < argc ? argv[*i + 1] : nullptr;
        if (next != nullptr && next[0] != '\0' &&
            std::strncmp(next, "--", 2) != 0 &&
            std::strstr(next, "://") == nullptr) {
            a->own_file = argv[++*i];
        }
        return Option::taken;
    }
    if (std::strcmp(w, "--image") != 0) {
        return Option::other;
    }
    if (a->kind == cli::WriteKind::recover) {
        dump_usage("recover writes what the module's journal names, with "
                   "no --image: a restore left part-written is recovered by "
                   "that restore again");
        return Option::refused;
    }
    if (*i + 1 >= argc || !cli::is_sha256(argv[*i + 1])) {
        dump_usage("--image takes an image's SHA-256: 64 hex digits");
        return Option::refused;
    }
    a->images.push_back(argv[++*i]);
    return Option::taken;
}

int read_write(int argc, char** argv, WriteArgs* a)
{
    for (int i = 2; i < argc; ++i) {
        Option o = flag_option(argv[i], a);
        if (o == Option::other) {
            o = value_option(argc, argv, &i, a);
        }
        if (o == Option::other) {
            o = image_option(argc, argv, &i, a);
        }
        if (o == Option::refused) {
            return kExitUsage;
        }
        if (o == Option::taken) {
            continue;
        }
        const char* w = argv[i];
        const bool second =
            a->kind == cli::WriteKind::restore && a->uri != nullptr;
        if (std::strncmp(w, "--", 2) == 0 ||
            (a->uri != nullptr && (!second || a->copy != nullptr))) {
            std::fprintf(stderr, "havne-cli: unexpected '%s'\n", w);
            usage(stderr);
            return kExitUsage;
        }
        (a->uri == nullptr ? a->uri : a->copy) = w;
    }
    return -1;
}

int check_images(const WriteArgs& a)
{
    std::vector<std::string> seen;
    for (const char* i : a.images) {
        const std::string h = cli::lower_hex(i);
        if (std::find(seen.begin(), seen.end(), h) != seen.end()) {
            return dump_usage("--image names each image once");
        }
        seen.push_back(h);
    }
    if (a.kind == cli::WriteKind::restore_raw && a.images.size() != 1) {
        return dump_usage("restore --raw needs the file's SHA-256, once: "
                          "--image <sha256>");
    }
    if (a.kind == cli::WriteKind::flash_file && a.images.size() != 1) {
        return dump_usage("flash --file needs the file's SHA-256, once: "
                          "--image <sha256>");
    }
    if (a.kind == cli::WriteKind::restore && a.images.size() > 1) {
        return dump_usage("--image names the copy's SHA-256, once");
    }
    return -1;
}

int take_file(WriteArgs* a)
{
    if (a->file == nullptr) {
        return -1;
    }
    if (a->kind != cli::WriteKind::flash) {
        return dump_usage("--file is flash's: a restore names its file with "
                          "--raw");
    }
    a->kind = cli::WriteKind::flash_file;
    return -1;
}

int check_write_args(WriteArgs* a)
{
    const char* cmd = command_word(a->kind);
    if (a->uri == nullptr) {
        std::fprintf(stderr, "havne-cli: %s needs a URI\n", cmd);
        return kExitUsage;
    }
    if (a->plugin == nullptr) {
        std::fprintf(stderr,
                     "havne-cli: %s needs the plugin whose plan it runs: "
                     "--plugin <pkg>\n",
                     cmd);
        return kExitUsage;
    }
    if (a->keep_codes && a->clear_caused) {
        return dump_usage("--keep-codes keeps the codes --clear-caused "
                          "clears: give one");
    }
    a->clear_caused = !a->keep_codes;
    if (a->kind == cli::WriteKind::flash && a->raw != nullptr) {
        return dump_usage("flash names your file with --file: --raw is "
                          "restore's");
    }
    const int rc = take_file(a);
    if (rc >= 0) {
        return rc;
    }
    if (a->own && a->kind != cli::WriteKind::flash &&
        a->kind != cli::WriteKind::flash_file) {
        return dump_usage("--own-restore is flash's: your word that you "
                          "hold a restore of your own, optional");
    }
    if (a->journal != nullptr && a->kind != cli::WriteKind::recover) {
        return dump_usage("--journal is recover's: the candidate journal "
                          "picked while no module answers the car's VIN");
    }
    if (a->kind == cli::WriteKind::recover && a->raw != nullptr) {
        return dump_usage("recover writes what the module's journal names: "
                          "no --raw");
    }
    if (a->kind == cli::WriteKind::restore) {
        if ((a->copy == nullptr) == (a->raw == nullptr)) {
            return dump_usage("restore needs one image: a copy's name in "
                              "the folder, or --raw <file>");
        }
        if (a->raw != nullptr) {
            a->kind = cli::WriteKind::restore_raw;
        }
    }
    return check_images(*a);
}

bool plan_fits(const WriteArgs& a, uint32_t index)
{
    ecuio_plugin_operation_t o;
    ecuio_plugin_operation_flash_t f{};
    f.struct_size = sizeof f;
    if (!plan_at(index, &o) || o.kind != ECUIO_OPERATION_KIND_FLASH ||
        ecuio_plugin_operation_flash(g_plugin, index, &f) != ECUIO_OK) {
        return false;
    }
    if (a.kind == cli::WriteKind::flash_file) {
        return true;
    }
    if (a.kind == cli::WriteKind::flash || a.kind == cli::WriteKind::recover) {
        return (f.flags & ECUIO_OPERATION_FLASH_RESTORE_ONLY) == 0;
    }
    return (f.flags & ECUIO_OPERATION_FLASH_RESTORE) != 0;
}

int pick_write_plan(WriteArgs* a)
{
    uint32_t count = 0;
    if (!(plugin_info(g_plugin).tiers & ECUIO_PLUGIN_TIER_OPERATION) ||
        ecuio_plugin_operation_count(g_plugin, &count) != ECUIO_OK) {
        count = 0;
    }
    std::string ids;
    uint32_t fits = 0;
    for (uint32_t i = 0; i < count; ++i) {
        ecuio_plugin_operation_t o;
        if (!plan_fits(*a, i) || !plan_at(i, &o)) {
            continue;
        }
        ids += (ids.empty() ? "" : ", ") + std::string(o.id);
        if (a->operation == nullptr ? fits == 0
                                    : std::strcmp(a->operation, o.id) == 0) {
            a->index = i;
        }
        fits += a->operation == nullptr || std::strcmp(a->operation, o.id) == 0
                    ? 1u
                    : 0u;
    }
    const char* cmd = command_word(a->kind);
    if (fits == 1 && a->keep_codes &&
        (cli::plan_closing(g_plugin, a->index) & kClearBits) != 0) {
        return dump_usage("the plan's own close clears the trouble codes: "
                          "--keep-codes can't keep them");
    }
    if (fits == 1) {
        return -1;
    }
    if (ids.empty()) {
        std::fprintf(stderr,
                     "havne-cli: the plugin declares no plan to %s (plugins "
                     "check lists its plans)\n",
                     cmd);
    } else if (a->operation != nullptr) {
        std::fprintf(stderr,
                     "havne-cli: the plugin declares no plan '%s' to %s: %s\n",
                     a->operation, cmd, ids.c_str());
    } else {
        std::fprintf(stderr,
                     "havne-cli: the plugin declares %u plans to %s: name "
                     "one with --operation (%s)\n",
                     fits, cmd, ids.c_str());
    }
    return kExitUsage;
}

int pick_folder(WriteArgs* a)
{
    if (a->folder != nullptr) {
        a->backups = a->folder;
        return -1;
    }
    const std::string home = cli::settings_home();
    if (home.empty()) {
        return dump_usage("no settings folder is known: name the backups "
                          "folder with --folder");
    }
    a->backups = home + "/backups";
    return -1;
}

} // namespace

bool file_sha256(const char* path, std::string* hex, std::string* why)
{
    std::string bytes;
    if (!read_whole(path, kImageFileMost, "image", &bytes, why)) {
        return false;
    }
    if (bytes.size() > kImageFileMost) {
        *why = "the image is larger than any plan writes";
        return false;
    }
    *hex = cli::sha256_hex(reinterpret_cast<const uint8_t*>(bytes.data()),
                           bytes.size());
    return true;
}

namespace {

std::vector<std::string> plan_images(uint32_t index)
{
    std::vector<std::string> out;
    ecuio_plugin_operation_t o;
    if (!plan_at(index, &o)) {
        return out;
    }
    for (uint32_t i = 0; i < o.step_count; ++i) {
        const uint8_t* bytes = nullptr;
        uint64_t n = 0;
        if (ecuio_plugin_operation_step_blob(g_plugin, index, i, &bytes, &n) ==
            ECUIO_OK) {
            out.push_back(cli::sha256_hex(bytes, static_cast<size_t>(n)));
        }
    }
    return out;
}

int imply_image(WriteArgs* a)
{
    const std::vector<std::string> want = plan_images(a->index);
    if (want.size() != 1) {
        return dump_usage("the plan writes several images: name each with "
                          "--image <sha256> (plugins check lists them)");
    }
    a->implied_image = want[0];
    a->images.push_back(a->implied_image.c_str());
    std::fprintf(stderr,
                 "havne-cli: flashing the plan's one image, SHA-256 "
                 "%s\n",
                 want[0].c_str());
    return -1;
}

int bind_flash(WriteArgs* ap)
{
    if (ap->images.empty()) {
        const int rc = imply_image(ap);
        if (rc >= 0) {
            return rc;
        }
    }
    const WriteArgs& a = *ap;
    std::vector<std::string> given;
    given.reserve(a.images.size());
    for (const char* i : a.images) {
        given.push_back(cli::lower_hex(i));
    }
    const cli::ImageCheck c =
        cli::check_plan_images(plan_images(a.index), given);
    if (c.stray >= 0) {
        std::fprintf(stderr,
                     "havne-cli: --image %s isn't one of the plan's "
                     "images (plugins check lists them): nothing was "
                     "asked of the module\n",
                     a.images[static_cast<size_t>(c.stray)]);
        return kExitUsage;
    }
    if (c.distinct != given.size()) {
        std::fprintf(stderr,
                     "havne-cli: the plan writes %zu images and --image "
                     "names %zu: name each once\n",
                     c.distinct, given.size());
        return kExitUsage;
    }
    return -1;
}

int copy_in_folder(WriteArgs* a)
{
    namespace fs = std::filesystem;
    const fs::path given = fs::u8path(a->copy);
    if (!given.has_parent_path()) {
        return -1;
    }
    std::error_code ec;
    if (!fs::equivalent(given.parent_path(), fs::u8path(a->backups), ec)) {
        std::fprintf(stderr,
                     "havne-cli: a restore takes a copy in the backups "
                     "folder (%s): copy it there, or name its folder with "
                     "--folder\n",
                     a->backups.c_str());
        return kExitUsage;
    }
    a->copy_name = given.filename().u8string();
    a->copy = a->copy_name.c_str();
    return -1;
}

int bind_file(WriteArgs* a)
{
    if (a->kind == cli::WriteKind::restore) {
        const int rc = copy_in_folder(a);
        if (rc >= 0) {
            return rc;
        }
    }
    if (a->kind == cli::WriteKind::restore && a->images.empty()) {
        return -1;
    }
    const std::string path =
        a->kind == cli::WriteKind::restore
            ? (std::filesystem::u8path(a->backups) /
               std::filesystem::u8path(a->copy))
                  .u8string()
            : std::string(a->kind == cli::WriteKind::flash_file ? a->file
                                                                : a->raw);
    std::string hex;
    std::string why;
    if (!file_sha256(path.c_str(), &hex, &why)) {
        std::fprintf(stderr, "havne-cli: %s\n", why.c_str());
        return kExitUsage;
    }
    if (hex != cli::lower_hex(a->images[0])) {
        std::fprintf(stderr,
                     "havne-cli: --image isn't the SHA-256 of %s: nothing "
                     "was asked of the module\n",
                     path.c_str());
        return kExitUsage;
    }
    return -1;
}

int bind_own(WriteArgs* a)
{
    std::string why;
    if (a->own_file != nullptr &&
        !file_sha256(a->own_file, &a->own_sha, &why)) {
        std::fprintf(stderr, "havne-cli: your restore file: %s\n", why.c_str());
        return kExitUsage;
    }
    return -1;
}

bool map_by_file(uint32_t index)
{
    ecuio_plugin_operation_t o;
    return plan_at(index, &o) && (o.flags & ECUIO_OPERATION_MAP_BY_FILE) != 0;
}

int pick_map(const WriteArgs& a)
{
    ecuio_plugin_flash_pick_t k{};
    k.struct_size = sizeof k;
    const ecuio_status_t st = ecuio_plugin_flash_pick(
        g_plugin, a.index, a.file, cli::lower_hex(a.images[0]).c_str(), &k);
    if (st != ECUIO_OK) {
        const char* words = ecuio_last_error_detail();
        std::fprintf(stderr, "havne-cli: %s%s\n", words,
                     std::strstr(words, "nothing was sent") != nullptr
                         ? ""
                         : ": nothing was asked of the module");
        return kExitUsage;
    }
    std::fprintf(stderr,
                 "havne-cli: the file is of memory map '%s': the flash writes "
                 "%llu of its %llu bytes in %u sectors%s\n",
                 k.map_id, static_cast<unsigned long long>(k.write_bytes),
                 static_cast<unsigned long long>(k.file_bytes), k.sector_count,
                 (k.flags & ECUIO_FLASH_PICK_BY_SIZE) != 0
                     ? " (picked by size; the map states no marks to check)"
                     : "");
    for (uint32_t i = 0; i < k.sector_count; ++i) {
        ecuio_plugin_operation_sector_t s{};
        s.struct_size = sizeof s;
        if (ecuio_plugin_flash_pick_sector(g_plugin, a.index, k.map, i, &s) ==
            ECUIO_OK) {
            std::fprintf(stderr, "havne-cli:   sector %08llX, %llu bytes\n",
                         static_cast<unsigned long long>(s.address),
                         static_cast<unsigned long long>(s.bytes));
        }
    }
    if ((k.flags & ECUIO_FLASH_PICK_NO_READ_BACK) != 0) {
        std::fprintf(stderr,
                     "havne-cli: dry run: no read-back plan yet (format 4 "
                     "dump plans): nothing was asked of the module\n");
        return 0;
    }
    return -1;
}

int bind_flash_file(WriteArgs* a)
{
    int rc = bind_file(a);
    rc = rc >= 0 ? rc : bind_own(a);
    return rc >= 0 || !map_by_file(a->index) ? rc : pick_map(*a);
}

int bind_image(WriteArgs* a)
{
    switch (a->kind) {
    case cli::WriteKind::flash: {
        if (map_by_file(a->index)) {
            return dump_usage("this plan writes a file you pick and finds "
                              "its memory map from it: flash --file <image> "
                              "--image <sha256>");
        }
        const int rc = bind_flash(a);
        return rc >= 0 ? rc : bind_own(a);
    }
    case cli::WriteKind::flash_file:
        return bind_flash_file(a);
    case cli::WriteKind::recover:
        return -1;
    default:
        return bind_file(a);
    }
}

int cmd_write(int argc, char** argv, cli::WriteKind kind)
{
    WriteArgs a;
    a.kind = kind;
    if (!take_consent_store(argc, argv, &a.consent_store)) {
        usage(stderr);
        return kExitUsage;
    }
    int rc = read_write(argc, argv, &a);
    rc = rc >= 0 ? rc : check_write_args(&a);
    rc = rc >= 0 ? rc : use_plugin(a.plugin, a.uri);
    rc = rc >= 0 ? rc : pick_write_plan(&a);
    rc = rc >= 0 ? rc : pick_folder(&a);
    rc = rc >= 0 ? rc : bind_image(&a);
    rc = rc >= 0 ? rc : need_consent(a.uri, a.plugin, a.consent_store);
    rc = rc >= 0 ? rc : check_run_words(a, true);
    return rc >= 0 ? rc : run_write(a);
}

} // namespace

int cmd_flash(int argc, char** argv)
{
    return cmd_write(argc, argv, cli::WriteKind::flash);
}

int cmd_restore(int argc, char** argv)
{
    return cmd_write(argc, argv, cli::WriteKind::restore);
}

int cmd_recover(int argc, char** argv)
{
    return cmd_write(argc, argv, cli::WriteKind::recover);
}

} // namespace cmd
