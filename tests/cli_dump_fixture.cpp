#include "operation_plan_support.h"
#include "plugin_flash_support.h"
#include "plugin_kernel_support.h"
#include "sim_kernel_image.h"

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

std::string kernel_package(const char* bytes = nullptr,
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
    return m.json();
}

std::string chain_package()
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
    return m.json();
}

} // namespace

int main(int argc, char** argv)
{
    if (argc == 3 && std::string(argv[1]) == "--chain") {
        return write_text(argv[2], chain_package()) ? 0 : 1;
    }
    if (argc == 3 && std::string(argv[1]) == "--flash") {
        return write_text(argv[2], flash_test::made(flash_test::Flash()).json())
                   ? 0
                   : 1;
    }
    if (argc == 3 && std::string(argv[1]) == "--clear") {
        session_operation::PlanShape p = session_operation::one_frame_plan();
        p.extra = R"("closing": [{"request": "04"}], )";
        return write_text(argv[2], session_operation::made({}, p).json()) ? 0
                                                                          : 1;
    }
    if (argc == 3 && std::string(argv[1]) == "--keyoff") {
        session_operation::PlanShape p = session_operation::one_frame_plan();
        p.extra =
            R"("close": "ignition_off", "closing": [{"request": "04", )"
            R"("to": "pcm"}, {"request": "14 FF FF FF", "each": true}], )";
        return write_text(argv[2], session_operation::made({}, p).json()) ? 0
                                                                          : 1;
    }
    if (argc != 4 && argc != 6) {
        std::fprintf(stderr, "usage: cli_dump_fixture <plain.json> "
                             "<kernel.json> <claimed.json> "
                             "[<long.json> <bare.json>]\n");
        return 2;
    }
    const std::string plain =
        session_operation::made({}, session_operation::one_frame_plan()).json();
    bool ok = write_text(argv[1], plain) &&
              write_text(argv[2], kernel_package(nullptr, "")) &&
              write_text(argv[3], kernel_package(nullptr, nullptr, true));
    if (argc == 6) {
        ok = ok && write_text(argv[4], kernel_package("16384")) &&
             write_text(argv[5],
                        kernel_package("16384", R"([{"request": "10 82"}])"));
    }
    if (!ok) {
        std::fprintf(stderr, "cli_dump_fixture: a file didn't write\n");
        return 1;
    }
    return 0;
}
