#ifndef ECUIO_STORE_READ_H
#define ECUIO_STORE_READ_H

#include "json.h"
#include "signal/signal_file_build.h"
#include "store_file.h"

#include <cstddef>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace ecuio_store_file {

template <class Entry>
store_io
read_text(const char* bytes, size_t size, size_t max_bytes, unsigned depth,
          void (*read_root)(const ecuio_json::Value&, std::vector<Entry>&),
          std::vector<Entry>* out, std::string* why)
{
    try {
        ecuio_json::Value root;
        ecuio_json::Error error;
        ecuio_json::Limits limits;
        limits.max_bytes = max_bytes;
        limits.max_depth = depth;
        if (!ecuio_json::parse(bytes, size, &root, &error, limits)) {
            if (error.out_of_memory) {
                return store_io::out_of_memory;
            }
            *why = error.to_string();
            return store_io::refused;
        }
        std::vector<Entry> list;
        try {
            read_root(root, list);
        } catch (const ecuio_sf::refused& r) {
            *why = "line " + std::to_string(r.line) + ", column " +
                   std::to_string(r.column) + ": " + r.words;
            return store_io::refused;
        }
        *out = std::move(list);
        return store_io::ok;
    } catch (const std::bad_alloc&) {
        return store_io::out_of_memory;
    }
}

struct store_names {
    const char* store;
    const char* keeps;
};

template <class Read>
store_io judge_bytes(std::string& bytes, size_t max, const store_names& names,
                     Read read, std::string* why)
{
    std::string words;
    if (bytes.size() > max) {
        words = "it is longer than " + std::to_string(max) + " bytes";
    } else {
        const store_io io = read(bytes, &words);
        if (io != store_io::refused) {
            return io;
        }
    }
    *why = std::string(names.store) + " doesn't read (" + words + "). " +
           names.keeps;
    return store_io::refused;
}

template <class Read>
store_io load_file(const std::string& path, size_t max, int open_errno,
                   const store_names& names, Read read, std::string* why)
{
    std::string bytes;
    std::string words;
    const file_read got = read_file(path, max, open_errno, &bytes, &words);
    if (got == file_read::none) {
        return store_io::ok;
    }
    if (got == file_read::failed) {
        *why = std::string(names.store) + " " + words;
        return store_io::refused;
    }
    return judge_bytes(bytes, max, names, read, why);
}

}

#endif
