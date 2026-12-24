#include "error_detail.h"
#include "operation/operation_pick.h"
#include "operation/operation_restore.h"
#include "plugin_loader.h"
#include "sha256.h"

#include <new>

namespace {

using ecuio_operation::plan;

ecuio_status_t refuse(const char* words)
{
    ecuio_detail_set("%s", words);
    return ECUIO_ERR_INVALID_ARGUMENT;
}

const plan* by_file_plan(const ecuio_plugin_t* plugin, uint32_t operation)
{
    return operation < plugin->operations.size() &&
                   plugin->operations[operation].by_file
               ? &plugin->operations[operation]
               : nullptr;
}

ecuio_status_t pick_of(const ecuio_plugin_t* plugin, uint32_t operation,
                       const char* path, const char* sha256_hex,
                       ecuio_plugin_flash_pick_t* out)
{
    std::vector<uint8_t> file;
    const ecuio_status_t st = ecuio_operation::image_read(path, &file);
    if (st != ECUIO_OK) {
        return st;
    }
    if (ecuio_operation::lower_hex(sha256_hex) !=
        ecuio_sha256::hex_of(file.data(), file.size())) {
        return refuse("the file's SHA-256 isn't the one named");
    }
    const ecuio_operation::pick found =
        ecuio_operation::pick_map(plugin->picks, operation, file);
    if (found.map == ecuio_operation::kNoMap) {
        return refuse(found.words.c_str());
    }
    const plan& p = plugin->picks[found.map][operation];
    ecuio_plugin_flash_pick_t pick{};
    pick.struct_size = sizeof pick;
    pick.flags = ecuio_operation::read_back_held(p, plugin->operations)
                     ? 0u
                     : ECUIO_FLASH_PICK_NO_READ_BACK;
    if (p.memory.marks.empty()) {
        pick.flags |= ECUIO_FLASH_PICK_BY_SIZE;
    }
    pick.map = static_cast<uint32_t>(found.map) + 1;
    pick.sector_count = static_cast<uint32_t>(p.writes.sectors.size());
    pick.file_bytes = file.size();
    pick.write_bytes = ecuio_operation::image_bytes(p);
    ecuio_sf::copy_text(pick.map_id, sizeof pick.map_id, p.memory.id);
    *out = pick;
    return ECUIO_OK;
}

}

extern "C" {

ecuio_status_t ecuio_plugin_flash_pick(const ecuio_plugin_t* plugin,
                                       uint32_t operation,
                                       const char* path_utf8,
                                       const char* sha256_hex,
                                       ecuio_plugin_flash_pick_t* out)
{
    ecuio_detail_clear();
    if (plugin == nullptr || path_utf8 == nullptr || sha256_hex == nullptr ||
        out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (out->struct_size < sizeof(ecuio_plugin_flash_pick_t) ||
        by_file_plan(plugin, operation) == nullptr || path_utf8[0] == '\0' ||
        std::strlen(sha256_hex) != 64) {
        return refuse("a flash's pick names a format 4 flash, a file and the "
                      "file's SHA-256: 64 hex digits");
    }
    try {
        return pick_of(plugin, operation, path_utf8, sha256_hex, out);
    } catch (const std::bad_alloc&) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
}

ecuio_status_t
ecuio_plugin_flash_pick_sector(const ecuio_plugin_t* plugin, uint32_t operation,
                               uint32_t map, uint32_t index,
                               ecuio_plugin_operation_sector_t* out)
{
    if (plugin == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (out->struct_size < sizeof(ecuio_plugin_operation_sector_t) ||
        by_file_plan(plugin, operation) == nullptr || map == 0 ||
        map > plugin->picks.size()) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const std::vector<ecuio_operation::sector>& list =
        plugin->picks[map - 1][operation].writes.sectors;
    if (index >= list.size()) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    ecuio_plugin_operation_sector_t s{};
    s.struct_size = sizeof s;
    s.address = list[index].address;
    s.bytes = list[index].bytes;
    *out = s;
    return ECUIO_OK;
}
}
