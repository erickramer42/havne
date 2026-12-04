#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size);

int main(int argc, char** argv)
{
#if defined(_WIN32)
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
    if (argc != 2) {
        fprintf(stderr, "usage: %s <seed folder>\n", argv[0]);
        return 2;
    }
    std::vector<std::filesystem::path> seeds;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(argv[1], ec)) {
        if (e.is_regular_file()) {
            seeds.push_back(e.path());
        }
    }
    if (ec || seeds.empty()) {
        fprintf(stderr, "no seeds in %s\n", argv[1]);
        return 2;
    }
    std::sort(seeds.begin(), seeds.end());
    for (const std::filesystem::path& p : seeds) {
        fprintf(stderr, "%s\n", p.filename().u8string().c_str());
        fflush(stderr);
        std::ifstream in(p, std::ios::binary);
        const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)),
                                         std::istreambuf_iterator<char>());
        LLVMFuzzerTestOneInput(bytes.data(), bytes.size());
    }
    printf("%zu seeds\n", seeds.size());
    return 0;
}
