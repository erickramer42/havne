#include "../core/operation/operation_plan_support.h"
#include "../core/plugin/plugin_flash_support.h"
#include "../core/plugin/plugin_kernel_support.h"
#include "../core/sim/sim_kernel_image.h"

#include <cstdio>
#include <string>

namespace {

bool write_text(const char* path, const std::string& text)
{
    FILE* f = std::fopen(path, "wb");
    if (f == nullptr) {
        return false;
    }
    const bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    return std::fclose(f) == 0 && ok;
}

// trap: a coverage stall of about 1 s outlasts a 1000 ms seed-to-key window
bool write_made(const char* path, conversation_test::Made m)
{
    const std::string from = R"("key_window_ms": 1000)";
    std::string& s = m.group.security;
    for (size_t at = s.find(from); at != std::string::npos;
         at = s.find(from, at)) {
        s.replace(at, from.size(), R"("key_window_ms": 4000)");
    }
    return write_text(path, m.json());
}

conversation_test::Made kernel_package(const char* bytes = nullptr,
                                       const char* functional = nullptr,
                                       bool claimed = false)
{
    kernel_test::Kernel k;
    if (bytes != nullptr) {
        k.ranges =
            R"({"step": "upload", "name": "code", "session": "programming", )"
            R"("address": "00080000", "bytes": )" +
            std::string(bytes) +
            R"(, "address_bytes": 4, "size_bytes": 4, "dfi": "00"})";
    }
    if (functional != nullptr) {
        k.functional = functional;
    }
    k.blob.resize(2000);
    ecuio_sim_kernel_image(k.blob.data(), 2000);
    if (claimed) {
        ecuio_sim_kernel_scramble(k.blob.data(), 2000);
        k.download_extra = R"(, "dfi": "01")";
        k.routine_extra = R"(, "option": "A55A0FF0")";
    }
    conversation_test::Made m = session_operation::made();
    m.operations = k.json();
    m.memory = k.map.json();
    m.files_extra = R"(, "kernel.bin": {"kind": "bin", "base64": ")" +
                    conversation_test::base64(k.blob) + "\"}";
    return m;
}

conversation_test::Made chain_package()
{
    conversation_test::Made m = session_operation::made();
    m.ecus = R"([{"id": "pcm", "rx": "7E8", "session": "extended"}])";
    m.data = R"({"havne_signals": 1, "signals": [{"key": "gated", )"
             R"("name": "Gated", "ecu": "pcm", "read": {"service": "22", )"
             R"("number": "D210"}, "field": {"byte": 0}}]})";
    m.operations =
        R"([{"id": "dump-code", "kind": "dump", "title": "The code", )"
        R"("ecu": "pcm", "level": "01", "leave": "reset", "closing": )"
        R"([{"request": "14 FF FF FF"}], "steps": )"
        R"([{"step": "upload", "name": "code", "session": "programming", )"
        R"("address": "00080000", "bytes": 8192, "address_bytes": 4, )"
        R"("size_bytes": 4, "dfi": "00"}]}])";
    return m;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc == 3 && std::string(argv[1]) == "--chain") {
        return write_made(argv[2], chain_package()) ? 0 : 1;
    }
    if (argc == 3 && std::string(argv[1]) == "--flash") {
        return write_made(argv[2], flash_test::made(flash_test::Flash())) ? 0
                                                                          : 1;
    }
    if (argc == 3 && std::string(argv[1]) == "--clear") {
        session_operation::PlanShape p = session_operation::one_frame_plan();
        p.extra = R"("closing": [{"request": "04"}], )";
        return write_made(argv[2], session_operation::made({}, p)) ? 0 : 1;
    }
    if (argc == 3 && std::string(argv[1]) == "--keyoff") {
        session_operation::PlanShape p = session_operation::one_frame_plan();
        p.extra =
            R"("close": "ignition_off", "closing": [{"request": "04", )"
            R"("to": "pcm"}, {"request": "14 FF FF FF", "each": true}], )";
        return write_made(argv[2], session_operation::made({}, p)) ? 0 : 1;
    }
    if (argc != 4 && argc != 6) {
        std::fprintf(stderr, "usage: cli_dump_fixture <plain.json> "
                             "<kernel.json> <claimed.json> "
                             "[<long.json> <bare.json>]\n");
        return 2;
    }
    bool ok =
        write_made(argv[1], session_operation::made(
                                {}, session_operation::one_frame_plan())) &&
        write_made(argv[2], kernel_package(nullptr, "")) &&
        write_made(argv[3], kernel_package(nullptr, nullptr, true));
    if (argc == 6) {
        ok = ok && write_made(argv[4], kernel_package("16384")) &&
             write_made(argv[5],
                        kernel_package("16384", R"([{"request": "10 82"}])"));
    }
    if (!ok) {
        std::fprintf(stderr, "cli_dump_fixture: a file didn't write\n");
        return 1;
    }
    return 0;
}
