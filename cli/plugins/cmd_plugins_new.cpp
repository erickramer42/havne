#include "plugin_lines.h"

#include "command_args.h"
#include "commands.h"
#include "common.h"
#include "profile_source.h"

#include "ecuio/core.h"
#include "ecuio/plugin.h"

#include <filesystem>
#include <string>
#include <system_error>

namespace cmd {

int run_plugins_pack(const PluginMakeArgs& args)
{
    Output out;
    write_start(out);
    char* text = nullptr;
    size_t length = 0;
    std::string why;
    const ecuio_status_t st = pack_package(args.package, &text, &length, &why);
    if (st != ECUIO_OK) {
        write_error(out, st, why.c_str());
        return ended(out, kExitConnect);
    }
    const MadeText m = made_text(st, text, length);
    if (!write_made_file(out, args.out, m)) {
        return ended(out, kExitFailed);
    }
    write_made_lines(out, m, cli::Written::packed, "");
    return ended(out, kExitOk);
}

namespace {

const char* const kNewData =
    "{\n"
    "  \"havne_signals\": 1,\n"
    "  \"name\": \"The first variant's signals\",\n"
    "  \"signals\": [\n"
    "    {\n"
    "      \"key\": \"example_value\",\n"
    "      \"name\": \"Example Value\",\n"
    "      \"ecu\": \"pcm\",\n"
    "      \"read\": {\"service\": \"22\", \"number\": \"1000\"},\n"
    "      \"field\": {\"byte\": 0, \"bits\": 16, \"order\": \"be\"},\n"
    "      \"scale\": 0.01,\n"
    "      \"decimals\": 1,\n"
    "      \"group\": \"vehicle\",\n"
    "      \"gauge\": {\"min\": 0, \"max\": 100}\n"
    "    }\n"
    "  ]\n"
    "}\n";

const char* const kNewFixture =
    "{\n"
    "  \"havne_fixtures\": 1,\n"
    "  \"values\": [\n"
    "    {\"variant\": \"base\", \"signal\": \"example_value\", \"value\": "
    "12.5}\n"
    "  ]\n"
    "}\n";

std::string new_manifest(const std::string& id)
{
    return "{\n"
           "  \"havne_plugin\": 4,\n"
           "  \"id\": \"" +
           id +
           "\",\n"
           "  \"name\": \"" +
           id +
           "\",\n"
           "  \"version\": \"0.1.0\",\n"
           "  \"notes\": \"Made by havne-cli plugins new: set the name, the "
           "source, the cars it matches and the module's address, then "
           "replace the example signal\",\n"
           "  \"requires\": {\"core\": \"0.9.3\"},\n"
           "  \"source\": {\"name\": \"Written by the plugin's author\", "
           "\"license\": \"MIT\"},\n"
           "  \"protocol\": \"uds\",\n"
           "  \"target\": \"pcm\",\n"
           "  \"match\": [{\"wmi\": [\"ZZZ\"], \"years\": [2020, 2030]}],\n"
           "  \"ecus\": [{\"id\": \"pcm\", \"rx\": \"7E8\"}],\n"
           "  \"variants\": [{\"id\": \"base\", \"files\": "
           "[\"data/base.json\"]}],\n"
           "  \"fixtures\": [\"fixtures/values.json\"]\n"
           "}\n";
}

bool id_ok(const std::string& id)
{
    if (id.empty() || id.size() > ECUIO_PLUGIN_ID_MAX) {
        return false;
    }
    for (const char c : id) {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) {
            return false;
        }
    }
    return id.front() != '-' && id.back() != '-';
}

bool make_folder(const std::string& path, std::string* why)
{
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::u8path(path), ec);
    if (ec) {
        *why = "the plugin's folder can't be made: " + ec.message();
        return false;
    }
    return true;
}

void remove_made(const std::string& root)
{
    std::error_code ec;
    std::filesystem::remove_all(std::filesystem::u8path(root), ec);
}

}

int run_plugins_new(const PluginMakeArgs& args)
{
    const std::string id = args.id;
    if (!id_ok(id)) {
        return refused_usage("plugins new --id takes 1 to 31 of a-z, 0-9 and "
                             "-, a letter or digit at each end");
    }
    Output out;
    write_start(out);
    const std::string root = args.package;
    std::string why;
    if (is_folder(args.package) || is_file(args.package)) {
        write_error(out, ECUIO_ERR_LOAD_FAILED,
                    "the plugin's folder exists already: plugins new makes a "
                    "new one");
        return ended(out, kExitFailed);
    }
    const std::string manifest = new_manifest(id);
    if (!make_folder(root + "/data", &why) ||
        !make_folder(root + "/fixtures", &why) ||
        !write_whole((root + "/manifest.json").c_str(), manifest, &why,
                     "the manifest") ||
        !write_whole((root + "/data/base.json").c_str(), kNewData, &why,
                     "the data file") ||
        !write_whole((root + "/fixtures/values.json").c_str(), kNewFixture,
                     &why, "the fixture file")) {
        remove_made(root);
        write_error(out, ECUIO_ERR_LOAD_FAILED, why.c_str());
        return ended(out, kExitFailed);
    }
    ecuio_plugin_t* p = nullptr;
    const ecuio_status_t st = load_package(args.package, &p, &why);
    if (st != ECUIO_OK) {
        remove_made(root);
        write_error(out, st, why.c_str());
        return ended(out, kExitConnect);
    }
    const ecuio_plugin_info_t info = plugin_info(p);
    {
        BigLine b(4096 + cli::kPluginLinePublisherBytes);
        cli::plugin_line(b.line, 0, p, info);
        write_line(out, b.line);
    }
    char lineage[ECUIO_PLUGIN_LINEAGE_LEN + 1] = {};
    ecuio_plugin_lineage(p, lineage, sizeof lineage);
    BigLine b(cli::written_line_bytes(""));
    cli::written_line(b.line, cli::Written::created, nullptr, info.version,
                      lineage, manifest.size(), "");
    write_line(out, b.line);
    ecuio_plugin_free(p);
    return ended(out, kExitOk);
}

}
