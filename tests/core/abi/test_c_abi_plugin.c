#include "test_c_abi_parts.h"

static const char kPackData[] =
    "{\"havne_signals\":1,\"signals\":[{\"key\":\"oil\",\"name\":\"Oil\","
    "\"ecu\":\"pcm\",\"read\":{\"service\":\"22\",\"number\":\"F40D\"},"
    "\"field\":{\"byte\":0}}]}";

static const char kPackManifest[] =
    "{\"havne_plugin\":1,\"id\":\"c-pack\",\"name\":\"C pack\","
    "\"version\":\"1.0.0\",\"requires\":{\"core\":\"0.1.0\"},"
    "\"source\":{\"name\":\"Havne's tests\"},\"tiers\":[\"data\"],"
    "\"ecus\":[{\"id\":\"pcm\",\"rx\":\"7E8\"}],"
    "\"variants\":[{\"id\":\"base\",\"files\":[\"a.json\"]}]}";

static int pack_read(void* user, const char* path, const char** bytes,
                     size_t* length)
{
    const char* text = (const char*)user;
    if (text == NULL || strcmp(path, "a.json") != 0) {
        return 1;
    }
    *bytes = text;
    *length = strlen(text);
    return 0;
}

static int c_abi_plugin_pack(void)
{
    char* out = NULL;
    size_t length = 7;
    ecuio_plugin_t* folder = NULL;
    ecuio_plugin_t* packed = NULL;
    ecuio_plugin_fingerprint_t before;
    ecuio_plugin_fingerprint_t after;
    const size_t manifest_length = sizeof kPackManifest - 1;
    int ok;

    out = (char*)1;
    ok = ecuio_plugin_pack(kPackManifest, manifest_length, pack_read,
                           (void*)kPackData, NULL, &length) ==
             ECUIO_ERR_NULL_ARGUMENT &&
         length == 0u &&
         ecuio_plugin_pack(kPackManifest, manifest_length, NULL,
                           (void*)kPackData, &out, &length) ==
             ECUIO_ERR_NULL_ARGUMENT &&
         out == NULL &&
         ecuio_plugin_pack(NULL, 5u, pack_read, (void*)kPackData, &out,
                           &length) == ECUIO_ERR_NULL_ARGUMENT &&
         out == NULL &&
         ecuio_plugin_pack(kPackManifest, manifest_length, pack_read, NULL,
                           &out, &length) == ECUIO_ERR_INVALID_ARGUMENT &&
         out == NULL && length == 0u &&
         ecuio_plugin_pack(kPackManifest, manifest_length, pack_read,
                           (void*)"{", &out, &length) ==
             ECUIO_ERR_INVALID_ARGUMENT &&
         out == NULL && length == 0u;
    if (!ok) {
        return 1;
    }
    if (ecuio_plugin_pack(kPackManifest, manifest_length, pack_read,
                          (void*)kPackData, &out, NULL) != ECUIO_OK ||
        out == NULL) {
        return 1;
    }
    ecuio_plugin_text_free(out);
    out = NULL;
    if (ecuio_plugin_pack(kPackManifest, manifest_length, pack_read,
                          (void*)kPackData, &out, &length) != ECUIO_OK ||
        out == NULL || strlen(out) != length ||
        strstr(out, "\"files\"") == NULL ||
        ecuio_plugin_load(kPackManifest, manifest_length, pack_read,
                          (void*)kPackData, &folder) != ECUIO_OK) {
        ecuio_plugin_text_free(out);
        return 1;
    }
    memset(&before, 0, sizeof before);
    memset(&after, 0, sizeof after);
    before.struct_size = (uint32_t)sizeof before;
    after.struct_size = (uint32_t)sizeof after;
    ok = ecuio_plugin_load(out, length, NULL, NULL, &packed) == ECUIO_OK &&
         ecuio_plugin_fingerprint(folder, &before) == ECUIO_OK &&
         ecuio_plugin_fingerprint(packed, &after) == ECUIO_OK &&
         memcmp(before.fingerprint, after.fingerprint,
                sizeof before.fingerprint) == 0;
    ecuio_plugin_free(packed);
    ecuio_plugin_free(folder);
    ecuio_plugin_text_free(out);
    return ok ? 0 : 1;
}

int c_abi_plugin(void)
{
    {
        static const char kTalker[] =
            "{\"havne_plugin\":2,\"id\":\"c-abi-talker\",\"name\":\"C ABI t"
            "alker\",\"version\":\"1.0.0\",\"requires\":{\"core\":\"0.1.0\""
            "},\"source\":{\"name\":\"Havne's tests\"},\"tiers\":[\"data\","
            "\"conversation\"],\"ecus\":[{\"id\":\"pcm\",\"rx\":\"7E8\"}],"
            "\"variants\":[{\"id\":\"base\",\"files\":[\"a.json\"]}],\"conv"
            "ersation\":{\"code\":{\"file\":\"guest.wasm\",\"sha256\":\"3d3"
            "854650ca1a655ba8aac88c18eb14befa0e552fc65033127dbd2a2e3a8428a"
            "\"},\"budget\":1000,\"ecus\":[\"pcm\"],\"services\":[{\"sid\":"
            "\"22\"},{\"sid\":\"27\",\"sub\":[\"03\",\"04\"]}],\"security\""
            ":[{\"ecu\":\"pcm\",\"level\":\"03\",\"seed_bytes\":4,\"key_byt"
            "es\":8,\"delay_ms\":10000,\"key_window_ms\":500}]},\"files\":{"
            "\"a.json\":{\"havne_signals\":1,\"signals\":[{\"key\":\"rpm\","
            "\"name\":\"Engine Speed\",\"ecu\":\"pcm\",\"read\":{\"service"
            "\":\"22\",\"number\":\"F40C\"},\"field\":{\"byte\":0,\"bits\":"
            "16},\"unit\":\"rpm\"}]},\"guest.wasm\":{\"kind\":\"wasm\",\"ba"
            "se64\":\"AGFzbQEAAAABDgNgAAF/YAJ/fwF/YAAAAwcGAAABAAECBQQBAQEBB"
            "0IGCWVjdWlvX2FiaQAADGVjdWlvX2J1ZmZlcgABBWJlZ2luAAIMbmV4dF9yZXF"
            "1ZXN0AAMGYWNjZXB0AAQDZW5kAAUKHgYEAEEBCwUAQYAICwQAQQALBABBAAsEA"
            "EEACwIACw==\"}}}";
        ecuio_plugin_t* plugin = NULL;
        ecuio_plugin_info_t about;
        ecuio_plugin_conversation_t talk;
        ecuio_plugin_service_t service;
        ecuio_plugin_security_level_t level;
        ecuio_plugin_conversation_ecu_t ecu;
        ecuio_plugin_fingerprint_t print;
        ecuio_plugin_publisher_t publisher;
        ecuio_consent_line_t line;
        uint32_t consent_set = 0u;
        char filled[8];
        size_t filled_length = 0u;
        size_t terms = 7u;
        int ok = 0;
        memset(&line, 0, sizeof line);
        line.struct_size = (uint32_t)sizeof line;
        memset(&publisher, 0, sizeof publisher);
        publisher.struct_size = sizeof publisher;
        memset(&print, 0, sizeof print);
        print.struct_size = sizeof print - 1u;
        memset(&ecu, 0, sizeof ecu);
        ecu.struct_size = sizeof ecu;
        memset(&about, 0, sizeof about);
        about.struct_size = sizeof about;
        memset(&talk, 0, sizeof talk);
        talk.struct_size = sizeof talk;
        memset(&service, 0, sizeof service);
        service.struct_size = sizeof service;
        memset(&level, 0, sizeof level);
        level.struct_size = sizeof level;
        if (ecuio_plugin_load(kTalker, sizeof kTalker - 1, NULL, NULL,
                              &plugin) != ECUIO_OK) {
            return 1;
        }
        ok = ecuio_plugin_info(plugin, &about) == ECUIO_OK &&
             about.tiers ==
                 (ECUIO_PLUGIN_TIER_DATA | ECUIO_PLUGIN_TIER_CONVERSATION) &&
             ecuio_plugin_conversation(plugin, &talk) == ECUIO_OK &&
             talk.code_bytes == 139u && talk.budget == 1000u &&
             talk.ecu_count == 1u && talk.service_count == 2u &&
             talk.level_count == 1u &&
             ecuio_plugin_conversation_ecu(plugin, 0, &ecu) == ECUIO_OK &&
             ecu.rx_id == 0x7E8u && ecu.tx_id == 0x7E0u &&
             strcmp(ecu.id, "pcm") == 0 &&
             ecuio_plugin_conversation_ecu(plugin, 1, &ecu) ==
                 ECUIO_ERR_INVALID_ARGUMENT &&
             ecuio_plugin_service(plugin, 1, &service) == ECUIO_OK &&
             service.struct_size == sizeof service && service.sid == 0x27u &&
             service.sub_count == 2u && service.subs[0] == 0x03u &&
             service.subs[1] == 0x04u &&
             ecuio_plugin_service(plugin, 2, &service) ==
                 ECUIO_ERR_INVALID_ARGUMENT &&
             ecuio_plugin_security_level(plugin, 0, &level) == ECUIO_OK &&
             level.struct_size == sizeof level && level.rx_id == 0x7E8u &&
             level.level == 0x03u && level.seed_bytes == 4u &&
             level.key_bytes == 8u && level.delay_ms == 10000u &&
             level.key_window_ms == 500u &&
             ecuio_plugin_security_level(plugin, 1, &level) ==
                 ECUIO_ERR_INVALID_ARGUMENT &&
             ecuio_plugin_register_merged(plugin, NULL, "x") ==
                 ECUIO_ERR_NULL_ARGUMENT;
        ok = ok && sizeof(ecuio_plugin_fingerprint_t) == 72u &&
             offsetof(ecuio_plugin_fingerprint_t, fingerprint) == 8u &&
             ecuio_plugin_fingerprint(plugin, &print) ==
                 ECUIO_ERR_INVALID_ARGUMENT &&
             print.struct_size == sizeof print - 1u;
        print.struct_size = sizeof print;
        ok = ok && ecuio_plugin_fingerprint(plugin, &print) == ECUIO_OK &&
             print.struct_size == sizeof print && print.flags == 0u &&
             (print.fingerprint[0] | print.fingerprint[31]) != 0;
        ok = ok && sizeof(ecuio_plugin_publisher_t) == 520u &&
             offsetof(ecuio_plugin_publisher_t, terms_sha256) == 456u &&
             offsetof(ecuio_plugin_publisher_t, flags) == 488u &&
             ecuio_plugin_publisher(plugin, &publisher) ==
                 ECUIO_ERR_INVALID_ARGUMENT &&
             ecuio_plugin_terms(plugin, NULL, 0, &terms) ==
                 ECUIO_ERR_INVALID_ARGUMENT &&
             terms == 7u;
        {
            ecuio_plugin_operation_t plan;
            ecuio_plugin_operation_step_t step;
            ecuio_plugin_operation_ident_t ident;
            ecuio_plugin_operation_kernel_t kernel;
            ecuio_plugin_operation_timing_t timing;
            ecuio_plugin_operation_closing_t closing;
            ecuio_plugin_operation_flash_t flash;
            ecuio_plugin_operation_sector_t sector;
            ecuio_plugin_memory_map_t map;
            ecuio_plugin_memory_range_t range;
            uint16_t erase = 0;
            const uint8_t* blob = NULL;
            uint64_t blob_bytes = 0;
            uint32_t plans = 7u;
            uint8_t option[ECUIO_PLUGIN_MAX_OPTION];
            size_t option_count = 7u;
            uint32_t confirm = 7u;
            memset(&kernel, 0, sizeof kernel);
            memset(&timing, 0, sizeof timing);
            timing.struct_size = sizeof timing;
            memset(&closing, 0, sizeof closing);
            closing.struct_size = sizeof closing;
            memset(&flash, 0, sizeof flash);
            flash.struct_size = sizeof flash;
            memset(&map, 0, sizeof map);
            map.struct_size = sizeof map;
            memset(&range, 0, sizeof range);
            range.struct_size = sizeof range;
            memset(&sector, 0, sizeof sector);
            sector.struct_size = sizeof sector;
            kernel.struct_size = sizeof kernel;
            memset(&plan, 0, sizeof plan);
            plan.struct_size = sizeof plan;
            memset(&step, 0, sizeof step);
            step.struct_size = sizeof step;
            memset(&ident, 0, sizeof ident);
            ident.struct_size = sizeof ident;
            ok = ok && ECUIO_PLUGIN_TIER_OPERATION == 0x4u &&
                 ECUIO_OPERATION_KIND_DUMP == 1u &&
                 ECUIO_OPERATION_CLASS_READ == 1u &&
                 ECUIO_OPERATION_CLASS_WRITE == 2u && ECUIO_STEP_READ == 1u &&
                 ECUIO_STEP_UPLOAD == 2u && ECUIO_STEP_DOWNLOAD == 3u &&
                 ECUIO_STEP_ROUTINE == 4u &&
                 ECUIO_OPERATION_KIND_KERNEL_READ == 2u &&
                 ECUIO_PLUGIN_MAX_STARTS == 8u &&
                 ECUIO_OPERATION_KIND_FLASH == 3u &&
                 ECUIO_PLUGIN_MAX_SECTORS == 64u &&
                 ECUIO_PLUGIN_PASS_MAX == 4u && ECUIO_PLUGIN_MAX_BOOT == 4u &&
                 ECUIO_PLUGIN_MAX_IDENT_VALUES == 16u &&
                 ECUIO_OPERATION_FLASH_OVERWRITE_SAFE == 0x1u &&
                 ECUIO_OPERATION_FLASH_RESTORE == 0x2u &&
                 ECUIO_OPERATION_FLASH_RESTORE_ONLY == 0x4u &&
                 ECUIO_PLUGIN_IDENT_BOOT == 0x1u &&
                 ECUIO_PLUGIN_MAX_OPTION == 16u &&
                 ECUIO_OPERATION_CLOSING_MODULES == 0x2u &&
                 ECUIO_CONFIRM_CLEAR_MODULES == 0x1000u &&
                 ECUIO_CONSENT_LINE_CLEAR_MODULES == 42u &&
                 ECUIO_CONSENT_LINE_OWN_RISK_READ == 47u &&
                 ECUIO_CONSENT_LINE_BLURB_READ == 48u &&
                 ECUIO_CONSENT_LINE_BLURB_WRITE == 49u &&
                 ECUIO_CONSENT_LINE_BLURB_PLUGIN == 50u &&
                 ECUIO_CONSENT_LINE_OWN_FILE == 51u &&
                 ECUIO_CHANNEL_NO_READS == 0x1u &&
                 ECUIO_MODULE_NO_READS == 0x2u &&
                 ecuio_plugin_operation_confirm(plugin, 0, &confirm) ==
                     ECUIO_ERR_INVALID_ARGUMENT &&
                 confirm == 7u &&
                 ecuio_plugin_operation_confirm(plugin, 0, NULL) ==
                     ECUIO_ERR_NULL_ARGUMENT &&
                 offsetof(ecuio_plugin_operation_step_t, option_len) == 76u &&
                 ecuio_plugin_operation_step_option(
                     plugin, 0, 0, option, sizeof option, &option_count) ==
                     ECUIO_ERR_INVALID_ARGUMENT &&
                 option_count == 7u &&
                 ecuio_plugin_operation_step_option(plugin, 0, 0, NULL, 1,
                                                    &option_count) ==
                     ECUIO_ERR_NULL_ARGUMENT &&
                 ECUIO_STEP_SESSION_PROGRAMMING == 2u &&
                 ECUIO_STEP_SESSION_EXTENDED == 3u &&
                 ECUIO_PLUGIN_MAX_OPERATIONS == 8u &&
                 ECUIO_PLUGIN_MAX_STEPS == 64u &&
                 ECUIO_PLUGIN_MAX_IDENTS == 8u &&
                 ecuio_plugin_operation_count(plugin, &plans) == ECUIO_OK &&
                 plans == 0u &&
                 ecuio_plugin_operation_count(NULL, &plans) ==
                     ECUIO_ERR_NULL_ARGUMENT &&
                 ecuio_plugin_operation(plugin, 0, &plan) ==
                     ECUIO_ERR_INVALID_ARGUMENT &&
                 ecuio_plugin_operation_step(plugin, 0, 0, &step) ==
                     ECUIO_ERR_INVALID_ARGUMENT &&
                 ecuio_plugin_operation_ident(plugin, 0, 0, &ident) ==
                     ECUIO_ERR_INVALID_ARGUMENT &&
                 ecuio_plugin_operation_ident_value(
                     plugin, 0, 0, 0, option, sizeof option, &option_count) ==
                     ECUIO_ERR_INVALID_ARGUMENT &&
                 ecuio_plugin_operation_boot(plugin, 0, 0, &sector) ==
                     ECUIO_ERR_INVALID_ARGUMENT &&
                 ecuio_plugin_operation_timing(plugin, 0, &timing) ==
                     ECUIO_ERR_INVALID_ARGUMENT &&
                 ecuio_plugin_operation_closing(plugin, 0, 0, &closing) ==
                     ECUIO_ERR_INVALID_ARGUMENT &&
                 ecuio_plugin_operation_kernel(plugin, 0, &kernel) ==
                     ECUIO_ERR_INVALID_ARGUMENT &&
                 ecuio_plugin_operation_blob(plugin, 0, &blob, &blob_bytes) ==
                     ECUIO_ERR_INVALID_ARGUMENT &&
                 ecuio_plugin_operation_kernel(NULL, 0, &kernel) ==
                     ECUIO_ERR_NULL_ARGUMENT &&
                 ecuio_plugin_operation_flash(plugin, 0, &flash) ==
                     ECUIO_ERR_INVALID_ARGUMENT &&
                 ecuio_plugin_operation_sector(plugin, 0, 0, &sector) ==
                     ECUIO_ERR_INVALID_ARGUMENT &&
                 ecuio_plugin_operation_step_blob(plugin, 0, 0, &blob,
                                                  &blob_bytes) ==
                     ECUIO_ERR_INVALID_ARGUMENT &&
                 ecuio_plugin_operation_flash(NULL, 0, &flash) ==
                     ECUIO_ERR_NULL_ARGUMENT &&
                 ecuio_plugin_operation(plugin, 0, NULL) ==
                     ECUIO_ERR_NULL_ARGUMENT &&
                 sizeof(ecuio_plugin_memory_map_t) == 72u &&
                 offsetof(ecuio_plugin_memory_map_t, did) == 40u &&
                 sizeof(ecuio_plugin_memory_range_t) == 48u &&
                 offsetof(ecuio_plugin_memory_range_t, erase_unit) == 24u &&
                 offsetof(ecuio_plugin_operation_t, memory_map) == 152u &&
                 ECUIO_MEMORY_BOOT == 1u && ECUIO_MEMORY_FLASH == 2u &&
                 ECUIO_MEMORY_RAM == 3u && ECUIO_MEMORY_ERASE_BARE == 0x1u &&
                 ECUIO_PLUGIN_MAX_MAPS == 4u &&
                 ECUIO_PLUGIN_MAX_RANGES == 16u &&
                 ECUIO_PLUGIN_MAX_ERASES == 4u &&
                 ecuio_plugin_memory_map_count(plugin, &plans) == ECUIO_OK &&
                 plans == 0u &&
                 ecuio_plugin_memory_map(plugin, 0, &map) ==
                     ECUIO_ERR_INVALID_ARGUMENT &&
                 ecuio_plugin_memory_range(plugin, 0, 0, &range) ==
                     ECUIO_ERR_INVALID_ARGUMENT &&
                 ecuio_plugin_memory_erase(plugin, 0, 0, &erase) ==
                     ECUIO_ERR_INVALID_ARGUMENT &&
                 ecuio_plugin_memory_value(plugin, 0, 0, option, sizeof option,
                                           &option_count) ==
                     ECUIO_ERR_INVALID_ARGUMENT &&
                 ecuio_plugin_memory_map_count(NULL, &plans) ==
                     ECUIO_ERR_NULL_ARGUMENT;
        }
        ok = ok && sizeof(ecuio_consent_record_t) == 416u &&
             offsetof(ecuio_consent_record_t, given_utc) == 8u &&
             offsetof(ecuio_consent_record_t, id) == 16u &&
             offsetof(ecuio_consent_record_t, fingerprint) == 64u &&
             offsetof(ecuio_consent_record_t, publisher) == 128u &&
             offsetof(ecuio_consent_record_t, name) == 256u &&
             offsetof(ecuio_consent_record_t, text_version) == 384u &&
             offsetof(ecuio_consent_record_t, set) == 388u &&
             offsetof(ecuio_consent_record_t, reserved) == 392u &&
             ECUIO_CONSENT_RECORD_FILE == 1u &&
             sizeof(ecuio_declared_print_t) == 56u &&
             offsetof(ecuio_declared_print_t, fingerprint) == 8u &&
             offsetof(ecuio_declared_print_t, reserved) == 40u &&
             ecuio_session_declared_prints(NULL, NULL, 0u, NULL) ==
                 ECUIO_ERR_NULL_ARGUMENT &&
             ecuio_consent_store_open(NULL, NULL) == ECUIO_ERR_NULL_ARGUMENT &&
             ecuio_consent_store_give_file(NULL, "{}", 2u, "a", 1u) ==
                 ECUIO_ERR_NULL_ARGUMENT &&
             ecuio_consent_store_close(NULL) == ECUIO_ERR_NULL_ARGUMENT &&
             ecuio_session_wants_consent(NULL, NULL) ==
                 ECUIO_ERR_NULL_ARGUMENT &&
             ECUIO_ERR_CONSENT_REQUIRED == 23;
        ok =
            ok &&
            sizeof(ecuio_consent_line_t) == 32u + 3u * sizeof(const char*) &&
            offsetof(ecuio_consent_line_t, key) == 16u &&
            offsetof(ecuio_consent_line_t, reserved) ==
                16u + 3u * sizeof(const char*) &&
            ecuio_consent_line(ECUIO_CONSENT_SET_CONVERSATION, 0, &line) ==
                ECUIO_OK &&
            line.id == ECUIO_CONSENT_LINE_HAVNE_1 &&
            strcmp(line.key, "asks") == 0 && line.heading[0] == 0 &&
            ecuio_confirm_line(ECUIO_CONFIRM_FLASH | ECUIO_CONFIRM_REPEAT, 0,
                               &line) == ECUIO_OK &&
            line.id == ECUIO_CONSENT_LINE_LOCKOUT_COUNT &&
            ecuio_confirm_line(ECUIO_CONFIRM_DUMP | ECUIO_CONFIRM_REPEAT, 0,
                               &line) == ECUIO_ERR_INVALID_ARGUMENT &&
            line.id == ECUIO_CONSENT_LINE_LOCKOUT_COUNT &&
            ecuio_confirm_line(ECUIO_CONFIRM_FLASH, 0, NULL) ==
                ECUIO_ERR_NULL_ARGUMENT &&
            ecuio_consent_title(ECUIO_CONSENT_SET_CONVERSATION,
                                ECUIO_CONSENT_PART_TITLE, &line) == ECUIO_OK &&
            line.id == ECUIO_CONSENT_LINE_TITLE_CONVERSATION &&
            ecuio_consent_fill("[K] [N]", NULL, NULL, 7u, 0u, filled,
                               sizeof filled, &filled_length) == ECUIO_OK &&
            strcmp(filled, "7 0") == 0 && filled_length == 3u &&
            ecuio_plugin_consent_set(plugin, &consent_set) == ECUIO_OK &&
            consent_set == ECUIO_CONSENT_SET_CONVERSATION &&
            ecuio_plugin_consent_set(plugin, NULL) == ECUIO_ERR_NULL_ARGUMENT &&
            ECUIO_CONSENT_TEXT_VERSION == 4u;
        if (ecuio_plugin_free(plugin) != ECUIO_OK || !ok) {
            return 1;
        }
    }
    {
        static const char kWrapped[] =
            "{\"havne_signals\":1,\"name\":\"C wrap\","
            "\"source\":{\"name\":\"Havne's tests\"},"
            "\"ecus\":[{\"id\":\"pcm\",\"rx\":\"7E8\"}],\"signals\":["
            "{\"key\":\"rpm\",\"name\":\"Engine Speed\",\"ecu\":\"pcm\","
            "\"read\":{\"service\":\"22\",\"number\":\"F40C\"},"
            "\"field\":{\"byte\":0,\"bits\":16},\"unit\":\"rpm\"}]}";
        ecuio_plugin_wrap_options_t options;
        ecuio_plugin_t* plugin = NULL;
        ecuio_plugin_info_t made;
        char lineage[ECUIO_PLUGIN_LINEAGE_LEN + 1];
        char* one = NULL;
        char* two = NULL;
        char* back = NULL;
        size_t one_length = 0;
        size_t two_length = 0;
        size_t back_length = 0;
        memset(&options, 0, sizeof options);
        options.struct_size = (uint32_t)sizeof options;
        options.id = "c-wrap";
        options.wmi = "ZZZ";
        options.years[0] = 2015u;
        options.years[1] = 2030u;
        if (ecuio_plugin_wrap(kWrapped, sizeof kWrapped - 1, &options, &one,
                              &one_length) != ECUIO_OK ||
            one == NULL || strlen(one) != one_length) {
            return 1;
        }
        if (ecuio_plugin_put_variant(one, one_length, "second", kWrapped,
                                     sizeof kWrapped - 1, &two,
                                     &two_length) != ECUIO_OK ||
            ecuio_plugin_drop_variant(two, two_length, "base", &back,
                                      &back_length) != ECUIO_OK ||
            ecuio_plugin_load(back, back_length, NULL, NULL, &plugin) !=
                ECUIO_OK) {
            ecuio_plugin_text_free(one);
            ecuio_plugin_text_free(two);
            ecuio_plugin_text_free(back);
            return 1;
        }
        ecuio_plugin_text_free(one);
        ecuio_plugin_text_free(two);
        ecuio_plugin_text_free(back);
        ecuio_plugin_text_free(NULL);
        memset(&made, 0, sizeof made);
        made.struct_size = (uint32_t)sizeof made;
        if (ecuio_plugin_info(plugin, &made) != ECUIO_OK ||
            strcmp(made.id, "c-wrap") != 0 ||
            strcmp(made.version, "1.2.0") != 0 || made.variant_count != 1u ||
            ecuio_plugin_lineage(plugin, lineage, sizeof lineage) != ECUIO_OK ||
            strlen(lineage) != ECUIO_PLUGIN_LINEAGE_LEN) {
            ecuio_plugin_free(plugin);
            return 1;
        }
        if (ecuio_plugin_free(plugin) != ECUIO_OK) {
            return 1;
        }
    }
    return c_abi_plugin_pack();
}
