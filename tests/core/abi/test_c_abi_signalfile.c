#include "test_c_abi_parts.h"

static int expr_names_fail(void)
{
    ecuio_expr_name_t names[2];
    uint32_t count = 0;
    memset(names, 0, sizeof names);
    if (ecuio_expr_names("boost * 2 + obd2.map", 20, names, 2, &count) !=
            ECUIO_OK ||
        count != 2u || strcmp(names[0].text, "boost") != 0 ||
        strcmp(names[1].text, "obd2.map") != 0) {
        return 1;
    }
    return ecuio_expr_names("boost +", 7, NULL, 0, &count) !=
               ECUIO_ERR_INVALID_ARGUMENT ||
           count != 0u;
}

static int def_module_fail(void)
{
    const ecuio_signal_set_t* obd2 = ecuio_obd2_signal_set();
    ecuio_signal_def_t copy = obd2->defs[0];
    return ecuio_signal_set_def_module(obd2, &obd2->defs[0]) != 0u ||
           ecuio_signal_set_def_module(obd2, &copy) != ECUIO_SIGNAL_MODULE_NONE;
}

static int wide_fail(void)
{
    static const uint8_t reply[8] = {0x12, 0x34, 0x56, 0x78,
                                     0x9A, 0xBC, 0xDE, 0xF0};
    ecuio_signal_def_t d;
    double v = 0.0;
    double lo = 0.0;
    double hi = 0.0;
    memset(&d, 0, sizeof d);
    d.kind = ECUIO_VALUE_UINT;
    d.byte_order = ECUIO_BYTE_ORDER_BE;
    d.bit_length = 40;
    d.scale = 1.0;
    if (ECUIO_BYTE_ORDER_BE_BITS != 2u || ECUIO_VALIDATE_ERR_BIT_RUN != 21 ||
        ecuio_validate_signal(&d) != ECUIO_VALIDATE_OK ||
        ecuio_decode_signal(&d, reply, sizeof reply, &v) != ECUIO_DECODE_OK ||
        v != 78187493530.0) {
        return 1;
    }
    d.byte_order = ECUIO_BYTE_ORDER_BE_BITS;
    d.bit_offset = 3;
    d.bit_length = 12;
    if (ecuio_validate_signal(&d) != ECUIO_VALIDATE_OK ||
        ecuio_decode_signal(&d, reply, sizeof reply, &v) != ECUIO_DECODE_OK ||
        v != 564.0 || ecuio_def_range(&d, &lo, &hi) != ECUIO_DECODE_OK ||
        lo != 0.0 || hi != 4095.0) {
        return 1;
    }
    d.bit_offset = 0;
    if (ecuio_decode_signal(&d, reply, 2, &v) != ECUIO_DECODE_ERR_PAST_PAYLOAD ||
        ecuio_decode_signal(&d, reply, 3, &v) != ECUIO_DECODE_OK) {
        return 1;
    }
    d.bit_offset = 3;
    d.bit_length = 4;
    if (ecuio_validate_signal(&d) != ECUIO_VALIDATE_ERR_BIT_RUN) {
        return 1;
    }
    d.bit_offset = 7;
    d.bit_length = 16;
    if (ecuio_validate_signal(&d) != ECUIO_VALIDATE_ERR_BIT_RUN) {
        return 1;
    }
    d.kind = ECUIO_VALUE_ENUM;
    d.bit_offset = 3;
    d.bit_length = 33;
    if (ecuio_validate_signal(&d) != ECUIO_VALIDATE_ERR_BIT_LENGTH) {
        return 1;
    }
    d.kind = ECUIO_VALUE_UINT;
    d.byte_order = ECUIO_BYTE_ORDER_LE;
    d.bit_length = 65;
    return ecuio_validate_signal(&d) != ECUIO_VALIDATE_ERR_BIT_LENGTH;
}

int c_abi_signalfile(void)
{
    if (wide_fail() != 0) {
        return 1;
    }
    {
        ecuio_signal_def_t byte_def;
        double lo = 0.0;
        double hi = 0.0;
        memset(&byte_def, 0, sizeof byte_def);
        byte_def.kind = ECUIO_VALUE_UINT;
        byte_def.bit_length = 8;
        byte_def.scale = 1.0;
        byte_def.offset = -40.0;
        if (ecuio_def_range(&byte_def, &lo, &hi) != ECUIO_DECODE_OK ||
            lo != -40.0 || hi != 215.0 ||
            ecuio_def_range(NULL, &lo, &hi) != ECUIO_DECODE_ERR_NULL ||
            strcmp(ecuio_signal_file_key(NULL, &byte_def), "") != 0 ||
            ecuio_signal_file_gauge(NULL, &byte_def) != NULL ||
            ecuio_signal_file_format(NULL) != 0u ||
            strcmp(ecuio_signal_file_expr(NULL, &byte_def), "") != 0 ||
            strcmp(ecuio_signal_file_description(NULL, &byte_def), "") != 0 ||
            ECUIO_DEF_FLAG_DESCRIBED != 2 ||
            ECUIO_SIGNAL_DESCRIPTION_MAX != 240 ||
            ECUIO_COMPUTED_PREV != 0x40u || ECUIO_COMPUTED_RATE != 0x41u ||
            ECUIO_COMPUTED_SMOOTH != 0x42u || ECUIO_COMPUTED_TOTAL != 0x43u ||
            ECUIO_COMPUTED_MAX_PAST != 4u || ECUIO_EVAL_WHY_PAST != 4u ||
            ECUIO_COMPUTED_SMOOTH_MIN_S != 0.1 ||
            ECUIO_COMPUTED_SMOOTH_MAX_S != 600.0) {
            return 1;
        }
    }
    {
        static const char kGauged[] =
            "{\"havne_signals\":1,\"name\":\"C gauges\","
            "\"source\":{\"name\":\"Havne's tests\"},"
            "\"ecus\":[{\"id\":\"pcm\",\"rx\":\"7E8\"}],\"signals\":["
            "{\"key\":\"volts\",\"name\":\"Module Volts\","
            "\"read\":{\"service\":\"01\",\"number\":\"42\"},"
            "\"field\":{\"byte\":0,\"bits\":16},\"scale\":0.001,\"unit\":\"V\","
            "\"gauge\":{\"min\":10,\"max\":16,\"warn_low\":11.5,"
            "\"warn_high\":15.25}},"
            "{\"key\":\"load\",\"name\":\"Load Share\","
            "\"read\":{\"service\":\"01\",\"number\":\"04\"},"
            "\"field\":{\"byte\":0,\"bits\":8},\"unit\":\"%\"},"
            "{\"key\":\"half\",\"name\":\"Half Volts\",\"kind\":\"computed\","
            "\"expr\":\"volts / 2\"}]}";
        static const char kPacked[] =
            "{\"havne_plugin\":1,\"id\":\"c-abi\",\"name\":\"C ABI\","
            "\"version\":\"1.0.0\",\"requires\":{\"core\":\"0.5.258\"},"
            "\"source\":{\"name\":\"Havne's tests\"},\"tiers\":[\"data\"],"
            "\"ecus\":[{\"id\":\"pcm\",\"rx\":\"7E8\"}],"
            "\"variants\":[{\"id\":\"base\",\"files\":[\"a.json\"]}],"
            "\"files\":{\"a.json\":{\"havne_signals\":1,"
            "\"source\":{\"name\":\"OBDb\",\"license\":\"CC-BY-SA-4.0\"},"
            "\"signals\":["
            "{\"key\":\"rpm\",\"name\":\"Engine Speed\",\"ecu\":\"pcm\","
            "\"read\":{\"service\":\"22\",\"number\":\"F40C\"},"
            "\"field\":{\"byte\":0,\"bits\":16},\"unit\":\"rpm\"}]}}}";
        ecuio_signal_file_t* file = NULL;
        ecuio_plugin_t* plugin = NULL;
        const ecuio_signal_gauge_t* gauge = NULL;
        const ecuio_signal_def_t* volts = NULL;
        const ecuio_signal_def_t* load = NULL;
        struct {
            ecuio_signal_source_t source;
            uint32_t after;
        } grown;
        ecuio_signal_source_t* const source = &grown.source;
        uint16_t major = 1;
        uint16_t minor = 1;
        uint16_t patch = 1;
        if (ecuio_signal_file_load_with(kGauged, sizeof kGauged - 1, 0x2u,
                                        &file) != ECUIO_ERR_INVALID_ARGUMENT ||
            file != NULL ||
            ecuio_signal_file_load_with(kGauged, sizeof kGauged - 1,
                                        ECUIO_SIGNAL_FILE_LOAD_SET,
                                        &file) != ECUIO_OK) {
            return 1;
        }
        ecuio_signal_file_free(file);
        file = NULL;
        if (ecuio_signal_file_load(kGauged, sizeof kGauged - 1, &file) !=
            ECUIO_OK) {
            return 1;
        }
        volts = ecuio_signal_file_find(file, "volts");
        load = ecuio_signal_file_find(file, "load");
        gauge = ecuio_signal_file_gauge(file, volts);
        if (volts == NULL || load == NULL || gauge == NULL ||
            gauge->min != 10.0 || gauge->max != 16.0 ||
            gauge->warn_low != 11.5 || gauge->warn_high != 15.25 ||
            gauge->flags != (ECUIO_GAUGE_WARN_LOW | ECUIO_GAUGE_WARN_HIGH) ||
            gauge->reserved[0] != 0u || gauge->reserved[1] != 0u ||
            gauge->reserved[2] != 0u ||
            ecuio_signal_file_gauge(file, load) != NULL ||
            ecuio_signal_file_gauge(file, NULL) != NULL ||
            ecuio_signal_file_format(file) != ECUIO_SIGNAL_FILE_FORMAT_OLDEST ||
            ECUIO_SIGNAL_FILE_FORMAT < ECUIO_SIGNAL_FILE_FORMAT_OLDEST ||
            strcmp(ecuio_signal_file_expr(file, volts), "") != 0 ||
            strcmp(ecuio_signal_file_expr(file,
                                          ecuio_signal_file_find(file, "half")),
                   "volts / 2") != 0) {
            ecuio_signal_file_free(file);
            return 1;
        }
        {
            ecuio_expr_check_t checked;
            char name[ECUIO_EXPR_REF_LEN];
            memset(&checked, 0, sizeof checked);
            checked.struct_size = (uint32_t)sizeof checked;
            if (ecuio_signal_file_check_expr(file, NULL, "volts * 2", 9,
                                             &checked) != ECUIO_OK ||
                checked.at != 0u || checked.format != 1u ||
                checked.depth != 1u || checked.program.input_count != 1u ||
                checked.program.input_ids[0] != volts->id ||
                ecuio_signal_file_check_expr(file, "half", "volts +", 7,
                                             &checked) !=
                    ECUIO_ERR_INVALID_ARGUMENT ||
                checked.at != 8u || checked.program.input_count != 0u ||
                ecuio_signal_file_expr_ref(file, volts, name, sizeof name) !=
                    ECUIO_OK ||
                strcmp(name, "volts") != 0 ||
                ecuio_signal_file_expr_ref(file, volts, name, 5) !=
                    ECUIO_ERR_INVALID_ARGUMENT ||
                expr_names_fail() || def_module_fail()) {
                ecuio_signal_file_free(file);
                return 1;
            }
            {
                ecuio_eval_input_t input;
                ecuio_eval_result_t result;
                uint16_t leaf = 0;
                uint32_t leaves = 0;
                memset(&checked, 0, sizeof checked);
                checked.struct_size = (uint32_t)sizeof checked;
                memset(&input, 0, sizeof input);
                input.def_id = volts->id;
                input.value = 12.5;
                memset(&result, 0, sizeof result);
                result.struct_size = (uint32_t)sizeof result;
                if (ecuio_signal_file_check_expr(file, NULL, "volts * 2", 9,
                                                 &checked) != ECUIO_OK ||
                    ecuio_signal_file_expr_leaves(file, &checked.program, &leaf,
                                                  1, &leaves) != ECUIO_OK ||
                    leaves != 1u || leaf != volts->id ||
                    ecuio_signal_file_evaluate(file, &checked.program, &input,
                                               1, &result) != ECUIO_OK ||
                    result.flags != ECUIO_EVAL_VALUE || result.value != 25.0 ||
                    result.why != ECUIO_EVAL_WHY_NONE) {
                    ecuio_signal_file_free(file);
                    return 1;
                }
                input.age_us = (uint64_t)ECUIO_VALUE_STALE_US + 1u;
                if (ecuio_signal_file_evaluate(file, &checked.program, &input,
                                               1, &result) != ECUIO_OK ||
                    result.flags != 0u || result.why != ECUIO_EVAL_WHY_STALE ||
                    result.leaf != volts->id ||
                    result.bound_us != ECUIO_VALUE_STALE_US) {
                    ecuio_signal_file_free(file);
                    return 1;
                }
            }
        }
        {
            size_t length = 0;
            const char* text = ecuio_signal_file_text(file, &length);
            if (length != sizeof kGauged - 1 || strcmp(text, kGauged) != 0) {
                ecuio_signal_file_free(file);
                return 1;
            }
        }
        memset(&grown, 0xAA, sizeof grown);
        source->struct_size = (uint32_t)sizeof grown;
        if (ecuio_signal_file_source(file, source) != ECUIO_OK ||
            source->struct_size != sizeof(ecuio_signal_source_t) ||
            grown.after != 0xAAAAAAAAu || source->flags != 0u ||
            source->reserved[5] != 0u ||
            strcmp(source->name, "Havne's tests") != 0 ||
            source->license[0] != 0 ||
            source->modified[ECUIO_SOURCE_TEXT_LEN - 1] != 0) {
            ecuio_signal_file_free(file);
            return 1;
        }
        {
            const ecuio_signal_set_t* keyed = ecuio_signal_file_set(file);
            ecuio_signal_key_t key;
            ecuio_signal_key_t keys[3];
            uint32_t count = 0;
            uint32_t index = 99;
            memset(&key, 0xAA, sizeof key);
            memset(keys, 0xAA, sizeof keys);
            if (sizeof(ecuio_signal_key_t) != 32u ||
                ECUIO_SIGNAL_KEY_LEN != 32u || ECUIO_SIGNAL_KEY_MAX != 31u ||
                ecuio_signal_address_key(NULL, &key) !=
                    ECUIO_ERR_NULL_ARGUMENT ||
                ecuio_signal_address_key(volts, NULL) !=
                    ECUIO_ERR_NULL_ARGUMENT ||
                ecuio_signal_address_key(volts, &key) != ECUIO_OK ||
                strcmp(key.text, "7E8:4142:2.0:16") != 0 ||
                key.text[ECUIO_SIGNAL_KEY_LEN - 1] != 0 ||
                ecuio_signal_set_keys(keyed, file, NULL, 0, &count) !=
                    ECUIO_OK ||
                count != 3u ||
                ecuio_signal_set_keys(keyed, file, NULL, 1, &count) !=
                    ECUIO_ERR_NULL_ARGUMENT ||
                count != 0u ||
                ecuio_signal_set_keys(NULL, NULL, keys, 3, &count) !=
                    ECUIO_ERR_NULL_ARGUMENT ||
                ecuio_signal_set_keys(keyed, file, keys, 3, NULL) !=
                    ECUIO_ERR_NULL_ARGUMENT ||
                ecuio_signal_set_keys(keyed, file, keys, 3, &count) !=
                    ECUIO_OK ||
                count != 3u || strcmp(keys[0].text, key.text) != 0 ||
                strcmp(keys[1].text, "7E8:4104:2.0:8") != 0 ||
                strcmp(keys[2].text, "half") != 0 ||
                ecuio_signal_set_find(keyed, keys, count, "half", &index) !=
                    ECUIO_OK ||
                index != 2u ||
                ecuio_signal_set_find(keyed, keys, count, "Load Share",
                                      &index) != ECUIO_OK ||
                index != 1u ||
                ecuio_signal_set_find(keyed, keys, count, "none", &index) !=
                    ECUIO_ERR_INVALID_ARGUMENT ||
                index != 1u ||
                ecuio_signal_set_find(keyed, keys, count, NULL, &index) !=
                    ECUIO_ERR_NULL_ARGUMENT) {
                ecuio_signal_file_free(file);
                return 1;
            }
        }
        ecuio_signal_file_free(file);
        if (ecuio_plugin_load(kPacked, sizeof kPacked - 1, NULL, NULL,
                              &plugin) != ECUIO_OK) {
            return 1;
        }
        if (ecuio_plugin_requires_core(plugin, &major, &minor, &patch) !=
                ECUIO_OK ||
            major != 0u || minor != 5u || patch != 258u ||
            ecuio_signal_file_source(ecuio_plugin_variant_file(plugin, 0),
                                     source) != ECUIO_OK ||
            strcmp(source->name, "OBDb") != 0 ||
            strcmp(source->license, "CC-BY-SA-4.0") != 0 ||
            source->flags != ECUIO_SOURCE_SHARE_ALIKE) {
            ecuio_plugin_free(plugin);
            return 1;
        }
        if (ecuio_plugin_free(plugin) != ECUIO_OK) {
            return 1;
        }
    }
    return 0;
}
