#include "../dump_file_support.h"
#include "../core/operation/session_flash_support.h"

#include <cstdio>
#include <fstream>
#include <string>

namespace {

using session_flash::Bytes;
using session_flash::kCode;
using session_flash::kSector;

bool write_text(const std::string& path, const std::string& text)
{
    std::ofstream f(path, std::ios::binary);
    f << text;
    return static_cast<bool>(f.flush());
}

// trap: a coverage stall of about 1 s outlasts a 1000 ms seed-to-key window
bool write_plugin(const std::string& path, std::string text)
{
    const std::string from = R"("key_window_ms": 1000)";
    for (size_t at = text.find(from); at != std::string::npos;
         at = text.find(from, at)) {
        text.replace(at, from.size(), R"("key_window_ms": 4000)");
    }
    return write_text(path, text);
}

std::string copy_of(const std::string& folder, const Bytes& bytes)
{
    ecuio_dump_file::record r = dump_file_test::record_of();
    ecuio_dump_file::range code;
    code.name = "code";
    code.step = ECUIO_DUMP_STEP_UPLOAD;
    code.session = ECUIO_DUMP_SESSION_PROGRAMMING;
    code.address = kCode;
    code.bytes = bytes.size();
    r.ranges = {code};
    r.vin.clear();
    ecuio_dump_file::ident hw;
    hw.did = ECUIO_SIM_HARDWARE_DID;
    hw.role = ECUIO_DUMP_ROLE_HARDWARE;
    const std::string text = ECUIO_SIM_HARDWARE_TEXT;
    hw.value.assign(text.begin(), text.end());
    r.idents = {hw};
    r.plugin_id = "talker";
    r.operation = "dump-code";
    const std::string file =
        ecuio_dump_file::build(r, bytes.data(), bytes.size());
    const std::string name = dump_file_test::name_for(file);
    return write_text(folder + "/" + name, file) ? name : "";
}

Bytes held_now()
{
    Bytes b(2 * kSector);
    for (uint32_t i = 0; i < 2 * kSector; ++i) {
        b[i] = ecuio_sim_memory_fill(kCode + i);
    }
    return b;
}

Bytes restored()
{
    Bytes b = held_now();
    for (uint32_t i = 0; i < kSector; ++i) {
        b[kSector + i] = static_cast<uint8_t>(i * 11 + 7);
    }
    return b;
}

void bound_by_hardware(flash_test::Flash& f)
{
    f.map.did = "D220";
    f.map.values = R"(["4841564E4553494D2D48572D30303031"])";
}

std::string flash_plugin()
{
    flash_test::Flash f = session_flash::restoring_flash();
    bound_by_hardware(f);
    f.op_extra = R"(, "leave": "reset", )"
                 R"("ident": [{"did": "D220", "role": "hardware"}])";
    return session_flash::flash_made(f).json();
}

std::string plans_plugin()
{
    flash_test::Flash two = session_flash::sim_flash();
    flash_test::Image second;
    second.name = "code2";
    second.address = "00081000";
    second.file = "code2.bin";
    second.blob.assign(two.images[0].blob.begin() + kSector,
                       two.images[0].blob.end());
    two.images[0].blob.resize(kSector);
    two.images.push_back(second);
    conversation_test::Made m = session_flash::flash_made(two);
    m.files_extra += R"(, "code2.bin": {"kind": "bin", "base64": ")" +
                     conversation_test::base64(second.blob) + "\"}";
    std::string restore = session_flash::restoring_flash(false).json();
    const std::string id = "\"flash-code\"";
    restore.replace(restore.find(id), id.size(), "\"restore-code\"");
    m.operations.pop_back();
    m.operations += ", " + restore.substr(1);
    return m.json();
}

std::string chain_plugin()
{
    const std::string ident =
        R"("ident": [{"did": "D220", "role": "hardware"}])";
    flash_test::Flash f = session_flash::restoring_flash(false);
    bound_by_hardware(f);
    f.op_extra = R"(, "leave": "reset", )"
                 R"("ident": [{"did": "D220", "role": "hardware"}])"
                 R"(, "closing": [{"request": "14 FF FF FF"}])";
    conversation_test::Made m = session_operation::made();
    m.operations =
        R"([{"id": "dump-code", "kind": "dump", "title": "The code", )"
        R"("ecu": "pcm", "level": "01", "leave": "reset", )" +
        ident +
        R"(, "steps": [{"step": "upload", "name": "code", )"
        R"("session": "programming", "address": "00080000", )"
        R"("bytes": 8192, "address_bytes": 4, "size_bytes": 4, )"
        R"("dfi": "00"}]}, )" +
        f.json().substr(1);
    m.memory = f.map.json();
    return m.json();
}

std::string pinned_plugin()
{
    flash_test::Flash f = session_flash::restoring_flash();
    bound_by_hardware(f);
    f.op_extra = R"(, "leave": "reset", "ident": [)"
                 R"({"did": "D220", "role": "hardware", "boot": true}])";
    return session_flash::flash_made(f).json();
}

std::string kernel_close_plugin()
{
    flash_test::Flash f = session_flash::kernel_flash();
    f.op_extra += R"(, "close": "ignition_off", )"
                  R"("closing": [{"request": "14 FF FF FF"}])";
    return session_flash::kernel_flash_made(f).json();
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 5 || argc > 9) {
        std::fprintf(stderr, "usage: cli_write_fixture <plugin.json> "
                             "<backups folder> <raw image> <plans.json> "
                             "[<chain.json> [<kernel.json> "
                             "[<kernel-close.json> [<pinned.json>]]]]\n");
        return 2;
    }
    const Bytes raw = restored();
    const std::string copy = copy_of(argv[2], restored());
    const std::string current = copy_of(argv[2], held_now());
    if (!write_plugin(argv[1], flash_plugin()) ||
        !write_plugin(argv[4], plans_plugin()) ||
        !write_text(argv[3], std::string(raw.begin(), raw.end())) ||
        (argc >= 6 && !write_plugin(argv[5], chain_plugin())) ||
        (argc >= 7 &&
         !write_plugin(argv[6], session_flash::kernel_flash_made().json())) ||
        (argc >= 8 && !write_plugin(argv[7], kernel_close_plugin())) ||
        (argc == 9 && !write_plugin(argv[8], pinned_plugin())) ||
        copy.empty() || current.empty()) {
        std::fprintf(stderr, "cli_write_fixture: a file didn't write\n");
        return 1;
    }
    std::printf("{\"copy\": \"%s\", \"current\": \"%s\"}\n", copy.c_str(),
                current.c_str());
    return 0;
}
