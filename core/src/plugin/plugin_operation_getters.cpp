#include "error_detail.h"
#include "operation/operation_plan.h"
#include "plugin_loader.h"

#include <algorithm>
#include <cstring>

namespace {

using ecuio_operation::plan;

/* The plan a getter names, or NULL: none without the tier */
const plan* plan_at(const ecuio_plugin_t* plugin, uint32_t operation)
{
    return operation < plugin->operations.size()
               ? &plugin->operations[operation]
               : nullptr;
}

ecuio_status_t range_of(const ecuio_plugin_t* plugin, uint32_t operation,
                        uint32_t index, bool boot,
                        ecuio_plugin_operation_sector_t* out)
{
    if (plugin == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const plan* p = plan_at(plugin, operation);
    if (p == nullptr || !p->has_flash ||
        out->struct_size < sizeof(ecuio_plugin_operation_sector_t)) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const std::vector<ecuio_operation::sector>& list =
        boot ? p->writes.boot : p->writes.sectors;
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

bool quiets_for_good(const plan& p)
{
    return p.helper.quiet_session != 0 && p.closing.empty();
}

bool any_pick_quiets_for_good(const ecuio_plugin_t* plugin, uint32_t operation,
                 const plan& p)
{
    if (!p.by_file) {
        return quiets_for_good(p);
    }
    return std::any_of(plugin->picks.begin(), plugin->picks.end(),
                       [&](const auto& map) {
                           return operation < map.size() &&
                                  quiets_for_good(map[operation]);
                       });
}

} // namespace

extern "C" {

ecuio_status_t ecuio_plugin_operation_count(const ecuio_plugin_t* plugin,
                                            uint32_t* count)
{
    if (plugin == nullptr || count == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *count = static_cast<uint32_t>(plugin->operations.size());
    return ECUIO_OK;
}

ecuio_status_t ecuio_plugin_operation(const ecuio_plugin_t* plugin,
                                      uint32_t index,
                                      ecuio_plugin_operation_t* out)
{
    if (plugin == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const plan* p = plan_at(plugin, index);
    if (p == nullptr || out->struct_size < sizeof(ecuio_plugin_operation_t)) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    ecuio_plugin_operation_t o{};
    o.struct_size = sizeof o;
    o.kind = p->kind;
    o.op_class = ecuio_operation::class_of(*p);
    o.rx_id = p->rx_id;
    o.tx_id = p->tx_id;
    o.level = p->level;
    o.step_count =
        static_cast<uint32_t>(p->steps.size()) + (p->has_kernel ? 2u : 0u);
    o.ident_count = static_cast<uint32_t>(p->idents.size());
    o.unlock_sessions = ecuio_operation::unlock_sessions(*p);
    o.image_bytes = ecuio_operation::image_bytes(*p);
    o.flags =
        (p->closing_ignored ? ECUIO_OPERATION_CLOSING_IGNORED : 0u) |
        (p->close_ignition_off ? ECUIO_OPERATION_CLOSE_IGNITION_OFF : 0u) |
        (p->by_file ? ECUIO_OPERATION_MAP_BY_FILE : 0u);
    o.leave = p->leave;
    o.closing_count = static_cast<uint32_t>(p->closing.size());
    o.memory_map = p->has_map ? p->map_index + 1 : 0u;
    ecuio_sf::copy_text(o.id, sizeof o.id, p->id);
    ecuio_sf::copy_text(o.title, sizeof o.title, p->title);
    *out = o;
    return ECUIO_OK;
}

ecuio_status_t ecuio_plugin_operation_step(const ecuio_plugin_t* plugin,
                                           uint32_t operation, uint32_t index,
                                           ecuio_plugin_operation_step_t* out)
{
    if (plugin == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const plan* p = plan_at(plugin, operation);
    const uint32_t lead = p != nullptr && p->has_kernel ? 2u : 0u;
    if (p == nullptr || index >= p->steps.size() + lead ||
        out->struct_size < sizeof(ecuio_plugin_operation_step_t)) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    ecuio_plugin_operation_step_t s{};
    s.struct_size = sizeof s;
    if (index < lead) {
        const ecuio_operation::kernel& k = p->helper;
        s.session = ECUIO_STEP_SESSION_PROGRAMMING;
        if (index == 0) {
            s.kind = ECUIO_STEP_DOWNLOAD;
            s.address = k.address;
            s.bytes = k.blob.size();
            s.address_bytes = k.address_bytes;
            s.size_bytes = k.size_bytes;
            s.dfi = k.dfi;
            ecuio_sf::copy_text(s.name, sizeof s.name, k.download_name);
        } else {
            s.kind = ECUIO_STEP_ROUTINE;
            s.routine_id = k.routine;
            s.option_len = k.option_len;
            ecuio_sf::copy_text(s.name, sizeof s.name, k.routine_name);
        }
        *out = s;
        return ECUIO_OK;
    }
    const ecuio_operation::step& from = p->steps[index - lead];
    s.kind = from.kind;
    s.session = from.session;
    s.address = from.address;
    s.bytes = from.bytes;
    s.chunk = from.chunk;
    s.address_bytes = from.address_bytes;
    s.size_bytes = from.size_bytes;
    s.dfi = from.dfi;
    ecuio_sf::copy_text(s.name, sizeof s.name, from.name);
    *out = s;
    return ECUIO_OK;
}

ecuio_status_t ecuio_plugin_operation_ident(const ecuio_plugin_t* plugin,
                                            uint32_t operation, uint32_t index,
                                            ecuio_plugin_operation_ident_t* out)
{
    if (plugin == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const plan* p = plan_at(plugin, operation);
    if (p == nullptr || index >= p->idents.size() ||
        out->struct_size < sizeof(ecuio_plugin_operation_ident_t)) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    ecuio_plugin_operation_ident_t d{};
    d.struct_size = sizeof d;
    d.did = p->idents[index].did;
    d.role = p->idents[index].role;
    d.flags = p->idents[index].boot ? ECUIO_PLUGIN_IDENT_BOOT : 0u;
    d.value_count = static_cast<uint32_t>(p->idents[index].values.size());
    *out = d;
    return ECUIO_OK;
}

ecuio_status_t ecuio_plugin_operation_ident_value(
    const ecuio_plugin_t* plugin, uint32_t operation, uint32_t ident,
    uint32_t index, uint8_t* out, size_t capacity, size_t* count)
{
    if (plugin == nullptr || count == nullptr ||
        (out == nullptr && capacity != 0)) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const plan* p = plan_at(plugin, operation);
    if (p == nullptr || ident >= p->idents.size() ||
        index >= p->idents[ident].values.size()) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const std::vector<uint8_t>& v = p->idents[ident].values[index];
    if (capacity != 0) {
        std::memcpy(out, v.data(), (std::min)(v.size(), capacity));
    }
    *count = v.size();
    return ECUIO_OK;
}

ecuio_status_t ecuio_plugin_operation_step_option(const ecuio_plugin_t* plugin,
                                                  uint32_t operation,
                                                  uint32_t index, uint8_t* out,
                                                  size_t capacity,
                                                  size_t* count)
{
    if (plugin == nullptr || count == nullptr ||
        (out == nullptr && capacity != 0)) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const plan* p = plan_at(plugin, operation);
    const size_t lead = p != nullptr && p->has_kernel ? 2u : 0u;
    if (p == nullptr || index >= p->steps.size() + lead) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const size_t n = lead != 0 && index == 1 ? p->helper.option_len : 0u;
    if (n != 0 && capacity != 0) {
        std::memcpy(out, p->helper.option, (std::min)(n, capacity));
    }
    *count = n;
    return ECUIO_OK;
}

ecuio_status_t
ecuio_plugin_operation_kernel(const ecuio_plugin_t* plugin, uint32_t operation,
                              ecuio_plugin_operation_kernel_t* out)
{
    if (plugin == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const plan* p = plan_at(plugin, operation);
    if (p == nullptr || !p->has_kernel ||
        out->struct_size < sizeof(ecuio_plugin_operation_kernel_t)) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const ecuio_operation::kernel& from = p->helper;
    ecuio_plugin_operation_kernel_t k{};
    k.struct_size = sizeof k;
    k.ram_address = from.ram_address;
    k.ram_bytes = from.ram_bytes;
    k.start_count = static_cast<uint32_t>(from.starts.size());
    for (size_t i = 0; i < from.starts.size(); ++i) {
        k.start[i] = from.starts[i];
    }
    k.quiet_session = from.quiet_session;
    k.quiet_keepalive = from.quiet_keepalive;
    k.keepalive_ms = from.keepalive_ms;
    k.stays = from.stays ? 1u : 0u;
    k.quiet_every_ms = from.quiet_every_ms;
    k.quiet_for_ms = from.quiet_for_ms;
    *out = k;
    return ECUIO_OK;
}

ecuio_status_t
ecuio_plugin_operation_timing(const ecuio_plugin_t* plugin, uint32_t operation,
                              ecuio_plugin_operation_timing_t* out)
{
    if (plugin == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const plan* p = plan_at(plugin, operation);
    if (p == nullptr ||
        out->struct_size < sizeof(ecuio_plugin_operation_timing_t)) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    ecuio_plugin_operation_timing_t t{};
    t.struct_size = sizeof t;
    t.entry_wait_ms = p->entry_wait_ms;
    t.settle_ms = p->settle_ms;
    t.unlock_pause_ms = p->unlock_pause_ms;
    t.step_pause_ms = p->step_pause_ms;
    t.retry_ms = p->retry_ms;
    *out = t;
    return ECUIO_OK;
}

ecuio_status_t
ecuio_plugin_operation_closing(const ecuio_plugin_t* plugin, uint32_t operation,
                               uint32_t index,
                               ecuio_plugin_operation_closing_t* out)
{
    if (plugin == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const plan* p = plan_at(plugin, operation);
    if (p == nullptr || index >= p->closing.size() ||
        out->struct_size < sizeof(ecuio_plugin_operation_closing_t)) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const ecuio_operation::closing_step& c = p->closing[index];
    ecuio_plugin_operation_closing_t r{};
    r.struct_size = sizeof r;
    r.flags = (c.functional ? ECUIO_OPERATION_CLOSING_FUNCTIONAL : 0u) |
              (c.to_rx != 0 ? ECUIO_OPERATION_CLOSING_TO : 0u) |
              (c.each ? ECUIO_OPERATION_CLOSING_EACH : 0u);
    r.to_rx = c.to_rx;
    r.length = c.len;
    std::memcpy(r.request, c.bytes, c.len);
    *out = r;
    return ECUIO_OK;
}

ecuio_status_t ecuio_plugin_operation_confirm(const ecuio_plugin_t* plugin,
                                              uint32_t operation, uint32_t* out)
{
    if (plugin == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const plan* p = plan_at(plugin, operation);
    if (p == nullptr) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    uint32_t c = ecuio_operation::clear_confirm_of(*p);
    for (const ecuio_operation::closing_step& s : p->closing) {
        c |= ecuio_operation::routine_fits(s) ? ECUIO_CONFIRM_ROUTINE : 0u;
    }
    if (any_pick_quiets_for_good(plugin, operation, *p)) {
        c |= ECUIO_CONFIRM_NO_WAY_BACK;
    }
    *out = c;
    return ECUIO_OK;
}

ecuio_status_t ecuio_plugin_operation_blob(const ecuio_plugin_t* plugin,
                                           uint32_t operation,
                                           const uint8_t** bytes,
                                           uint64_t* length)
{
    if (plugin == nullptr || bytes == nullptr || length == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const plan* p = plan_at(plugin, operation);
    if (p == nullptr || !p->has_kernel) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    *bytes = p->helper.blob.data();
    *length = p->helper.blob.size();
    return ECUIO_OK;
}

ecuio_status_t ecuio_plugin_operation_flash(const ecuio_plugin_t* plugin,
                                            uint32_t operation,
                                            ecuio_plugin_operation_flash_t* out)
{
    if (plugin == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const plan* p = plan_at(plugin, operation);
    if (p == nullptr || !p->has_flash ||
        out->struct_size < sizeof(ecuio_plugin_operation_flash_t)) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const ecuio_operation::flash& from = p->writes;
    ecuio_plugin_operation_flash_t f{};
    f.struct_size = sizeof f;
    f.flags =
        (from.overwrite_safe ? ECUIO_OPERATION_FLASH_OVERWRITE_SAFE : 0u) |
        (from.restore ? ECUIO_OPERATION_FLASH_RESTORE : 0u) |
        (ecuio_operation::restore_only(*p) ? ECUIO_OPERATION_FLASH_RESTORE_ONLY
                                           : 0u) |
        (p->has_kernel ? ECUIO_OPERATION_FLASH_HELPER : 0u);
    f.erase_routine = from.erase;
    f.check_routine = from.check;
    f.pass_len = static_cast<uint8_t>(from.pass.size());
    std::copy(from.pass.begin(), from.pass.end(), f.pass);
    f.sector_count = static_cast<uint32_t>(from.sectors.size());
    f.boot_count = static_cast<uint32_t>(from.boot.size());
    *out = f;
    return ECUIO_OK;
}

ecuio_status_t
ecuio_plugin_operation_sector(const ecuio_plugin_t* plugin, uint32_t operation,
                              uint32_t index,
                              ecuio_plugin_operation_sector_t* out)
{
    return range_of(plugin, operation, index, false, out);
}

ecuio_status_t ecuio_plugin_operation_boot(const ecuio_plugin_t* plugin,
                                           uint32_t operation, uint32_t index,
                                           ecuio_plugin_operation_sector_t* out)
{
    return range_of(plugin, operation, index, true, out);
}

ecuio_status_t ecuio_plugin_operation_step_blob(const ecuio_plugin_t* plugin,
                                                uint32_t operation,
                                                uint32_t index,
                                                const uint8_t** bytes,
                                                uint64_t* length)
{
    if (plugin == nullptr || bytes == nullptr || length == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const plan* p = plan_at(plugin, operation);
    const uint32_t lead = p != nullptr && p->has_kernel ? 2u : 0u;
    if (p == nullptr || !p->has_flash || index < lead ||
        index - lead >= p->steps.size()) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    if (ecuio_operation::restore_only(*p)) {
        ecuio_detail_set("this plan carries no image: flash a file of your own with it");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    *bytes = p->steps[index - lead].blob.data();
    *length = p->steps[index - lead].blob.size();
    return ECUIO_OK;
}

} // extern "C"
