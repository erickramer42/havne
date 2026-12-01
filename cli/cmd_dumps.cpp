#include "dump_lines.h"
#include "jsonl.h"

#include "commands.h"
#include "common.h"

#include "ecuio/core.h"
#include "ecuio/dump.h"

#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace cmd {

namespace {

int verify_interrupted(void*)
{
    return g_interrupted.load() ? 1 : 0;
}

bool read_info(const ecuio_dump_t* d, cli::CopyCheck* c)
{
    c->info.struct_size = sizeof c->info;
    if (ecuio_dump_get_info(d, &c->info) != ECUIO_OK) {
        c->words = "the copy opened, but its info doesn't read";
        return false;
    }
    for (uint32_t i = 0; i < c->info.range_count; ++i) {
        ecuio_dump_range_t r{};
        r.struct_size = sizeof r;
        if (ecuio_dump_get_range(d, i, &r) != ECUIO_OK) {
            c->words = "the copy opened, but its range " + std::to_string(i) +
                       " doesn't read";
            return false;
        }
        c->ranges.push_back(r);
    }
    return true;
}

ecuio_status_t check_copy(const char* path, cli::CopyCheck* c)
{
    ecuio_dump_t* d = nullptr;
    if (ecuio_dump_open(path, &d) != ECUIO_OK) {
        c->words = ecuio_last_error_detail();
        return ECUIO_ERR_LOAD_FAILED;
    }
    if (!read_info(d, c)) {
        ecuio_dump_close(d);
        c->ranges.clear();
        return ECUIO_ERR_LOAD_FAILED;
    }
    c->opened = true;
    char name[ECUIO_DUMP_NAME_MAX] = {};
    const ecuio_status_t st =
        ecuio_dump_verify(d, verify_interrupted, nullptr, name, sizeof name);
    if (st != ECUIO_OK && st != ECUIO_ERR_CANCELED) {
        c->words = ecuio_last_error_detail();
    }
    ecuio_dump_close(d);
    c->ok = st == ECUIO_OK;
    c->name = name;
    return st;
}

void say_compare(const cli::CopyCompare& cmp)
{
    if (cmp.identical()) {
        std::fprintf(stderr,
                     "havne-cli: the %zu copies hold the same image, read "
                     "from the same module and addresses\n",
                     cmp.files);
    } else if (cmp.verified < cmp.files) {
        std::fprintf(stderr,
                     "havne-cli: %zu of the %zu copies verify, so they "
                     "aren't judged identical\n",
                     cmp.verified, cmp.files);
    } else {
        std::fprintf(stderr,
                     "havne-cli: the %zu copies hold %zu different images\n",
                     cmp.files, cmp.contents);
    }
    if (cmp.distinct < cmp.verified) {
        std::fprintf(stderr,
                     "havne-cli: only %zu of the %zu copies that verify are "
                     "different files: a file given twice, or a copy of one, "
                     "is one read\n",
                     cmp.distinct, cmp.verified);
    }
}

} // namespace

int run_dumps_verify(const std::vector<const char*>& files)
{
    Output out;
    install_handlers();
    write_start(out);
    out.flush();
    std::vector<cli::CopyCheck> copies;
    for (const char* path : files) {
        cli::CopyCheck c;
        if (check_copy(path, &c) == ECUIO_ERR_CANCELED) {
            return ended_interrupted(out);
        }
        BigLine b(cli::copy_line_bytes(c, path));
        cli::copy_line(b.line, c, path);
        write_line(out, b.line);
        if (!c.ok) {
            std::fprintf(stderr, "havne-cli: %s doesn't verify: %s\n", path,
                         c.words.c_str());
        }
        copies.push_back(std::move(c));
    }
    const cli::CopyCompare cmp = cli::compare_copies(copies);
    if (files.size() > 1) {
        char buf[256];
        cli::Line l(buf, sizeof buf);
        cli::compare_line(l, cmp);
        write_line(out, l);
        say_compare(cmp);
    }
    return ended(out, cmp.verified == cmp.files ? kExitOk : kExitConnect);
}

int cmd_dumps(int argc, char** argv)
{
    std::vector<const char*> files;
    for (int i = 3; i < argc; ++i) {
        if (std::strncmp(argv[i], "--", 2) == 0) {
            std::fprintf(stderr, "havne-cli: unexpected '%s'\n", argv[i]);
            usage(stderr);
            return kExitUsage;
        }
        files.push_back(argv[i]);
    }
    if (argc < 3 || std::strcmp(argv[2], "verify") != 0 || files.empty()) {
        std::fprintf(stderr,
                     "havne-cli: dumps takes verify <file> [<file>...]\n");
        usage(stderr);
        return kExitUsage;
    }
    return run_dumps_verify(files);
}

} // namespace cmd
