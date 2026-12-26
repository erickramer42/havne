#include "test_c_abi_parts.h"

static void no_conditions(const ecuio_condition_event_t* events, uint32_t count,
                          void* user_data)
{
    (void)events;
    (void)count;
    (void)user_data;
}

static void no_findings(const ecuio_check_finding_t* findings, uint32_t count,
                        void* user_data)
{
    (void)findings;
    (void)count;
    (void)user_data;
}

static int c_abi_session_checks(ecuio_session_t* session)
{
    ecuio_check_options_t options;
    ecuio_check_summary_t summary;
    ecuio_check_finding_t finding;
    ecuio_queue_t* queue = NULL;
    uint32_t count = 99u;
    uint64_t dropped = 99u;
    int ok = 0;
    memset(&options, 0, sizeof options);
    ok =
        ecuio_queue_open(session, ECUIO_QUEUE_CHECKS, 4u, &queue) == ECUIO_OK &&
        ecuio_register_checks_callback(session, no_findings, NULL) ==
            ECUIO_OK &&
        ecuio_session_set_checks(session, &options) == ECUIO_OK &&
        ecuio_session_get_check_summary(session, &summary) == ECUIO_OK &&
        summary.frames == 0u &&
        ecuio_queue_read_checks(queue, &finding, 1u, &count, &dropped, 0u) ==
            ECUIO_OK &&
        count == 0u && dropped == 0u &&
        ecuio_session_set_checks(session, NULL) == ECUIO_OK &&
        ecuio_unregister_checks_callback(session, no_findings, NULL) ==
            ECUIO_OK &&
        ecuio_session_set_checks(NULL, &options) == ECUIO_ERR_NULL_ARGUMENT &&
        ecuio_register_checks_callback(NULL, no_findings, NULL) ==
            ECUIO_ERR_NULL_ARGUMENT &&
        ecuio_session_get_check_summary(NULL, &summary) ==
            ECUIO_ERR_NULL_ARGUMENT &&
        ecuio_queue_read_checks(NULL, &finding, 1u, &count, &dropped, 0u) ==
            ECUIO_ERR_NULL_ARGUMENT &&
        ECUIO_CHECK_SESSION_IDS == 512u && ECUIO_CHECK_FINDING_OPEN == 0x4u &&
        ECUIO_CHECK_IDS_FULL == 0x8u && ECUIO_CONDITION_IDS_FULL == 0x20u &&
        ECUIO_CHECK_INSTANT_US == 1000000u;
    ecuio_queue_close(queue);
    return ok;
}

int c_abi_conditions(void)
{
    static const char kConditions[] =
        "{\"havne_conditions\":1,\"name\":\"C conditions\","
        "\"checks\":{\"gap\":2},\"conditions\":["
        "{\"key\":\"revs\",\"name\":\"Revs\","
        "\"when\":{\"signal\":[\"id:1001\",\"obd2.rpm\"],"
        "\"unit\":\"RPM\",\"above\":6500,\"clear\":6000},"
        "\"for\":0.5,\"alert\":{\"level\":\"warning\",\"banner\":true}}]}";
    ecuio_condition_set_t* set = NULL;
    ecuio_condition_info_t info;
    ecuio_condition_term_t term;
    ecuio_condition_binding_t binding;
    ecuio_check_options_t checks;
    int ok = 0;

    if (ecuio_condition_set_load(NULL, 1, &set) != ECUIO_ERR_NULL_ARGUMENT ||
        ecuio_condition_set_count(NULL) != 0u ||
        strcmp(ecuio_condition_set_name(NULL), "") != 0 ||
        ecuio_condition_set_checks(NULL, &checks) != ECUIO_ERR_NULL_ARGUMENT ||
        ecuio_condition_set_get(NULL, 0, &info) != ECUIO_ERR_NULL_ARGUMENT ||
        ecuio_condition_set_get_term(NULL, 0, 0, &term) !=
            ECUIO_ERR_NULL_ARGUMENT ||
        ecuio_condition_set_resolve(NULL, 0, NULL, NULL, &binding) !=
            ECUIO_ERR_NULL_ARGUMENT ||
        sizeof(ecuio_recording_evaluation_t) != 64 ||
        offsetof(ecuio_recording_evaluation_t, torn_rows) != 24 ||
        ecuio_recording_evaluate(".", NULL, NULL, NULL, NULL, NULL, NULL) !=
            ECUIO_ERR_NULL_ARGUMENT) {
        return 1;
    }
    ecuio_condition_set_free(NULL);
    if (ecuio_condition_set_load(kConditions, sizeof kConditions - 1, &set) !=
        ECUIO_OK) {
        return 1;
    }
    ok = ecuio_condition_set_count(set) == 1u &&
         strcmp(ecuio_condition_set_name(set), "C conditions") == 0 &&
         ecuio_condition_set_checks(set, &checks) == ECUIO_OK &&
         checks.gap_us == 2000000u &&
         ecuio_condition_set_get(set, 0, &info) == ECUIO_OK &&
         strcmp(info.key, "revs") == 0 && strcmp(info.name, "Revs") == 0 &&
         info.flags == 0u &&
         info.uses ==
             (ECUIO_CONDITION_USE_ALERT | ECUIO_CONDITION_ALERT_BANNER) &&
         info.alert_level == ECUIO_ALERT_WARNING && info.term_count == 1u &&
         info.for_us == 500000u &&
         ecuio_condition_set_get_term(set, 0, 0, &term) == ECUIO_OK &&
         term.kind == ECUIO_TERM_SIGNAL && term.test == ECUIO_TERM_ABOVE &&
         term.level == 6500.0 && term.clear == 6000.0 &&
         term.flags == (ECUIO_TERM_HAS_CLEAR | ECUIO_TERM_HAS_UNIT) &&
         strcmp(term.unit, "RPM") == 0 && term.reference_count == 2u &&
         term.references[0].kind == ECUIO_REFERENCE_ID &&
         term.references[1].id == ECUIO_OBD2_SIG_RPM_ID &&
         strcmp(term.references[1].text, "obd2.rpm") == 0 &&
         ecuio_condition_set_resolve(set, 0, ecuio_obd2_signal_set(), NULL,
                                     &binding) == ECUIO_OK &&
         binding.why == ECUIO_CONDITION_WHY_NONE &&
         binding.why_term == UINT32_MAX && binding.term_count == 1u &&
         binding.reference[0] == 1u &&
         binding.signal_id[0] == ECUIO_OBD2_SIG_RPM_ID &&
         ecuio_condition_set_get(set, 1, &info) == ECUIO_ERR_INVALID_ARGUMENT;
    if (ok) {
        ecuio_session_t* session = NULL;
        ecuio_queue_t* queue = NULL;
        ecuio_condition_state_t state;
        ecuio_condition_event_t event;
        uint32_t count = 99u;
        uint64_t dropped = 99u;
        ok = ecuio_session_create("mock://c?profile=obd2", &session) ==
                 ECUIO_OK &&
             ecuio_queue_open(session, ECUIO_QUEUE_CONDITIONS, 4u, &queue) ==
                 ECUIO_OK &&
             ecuio_register_conditions_callback(session, no_conditions, NULL) ==
                 ECUIO_OK &&
             ecuio_session_set_conditions(session, set, NULL) == ECUIO_OK &&
             ecuio_session_get_condition_states(session, &state, 1u, &count) ==
                 ECUIO_OK &&
             count == 1u && state.state == ECUIO_CONDITION_OFF &&
             state.flags == ECUIO_CONDITION_STALE && state.generation == 1u &&
             state.why == ECUIO_CONDITION_WHY_NONE &&
             ecuio_queue_read_conditions(queue, &event, 1u, &count, &dropped,
                                         0u) == ECUIO_OK &&
             count == 0u && dropped == 0u &&
             ecuio_unregister_conditions_callback(session, no_conditions,
                                                  NULL) == ECUIO_OK &&
             ecuio_session_set_conditions(NULL, set, NULL) ==
                 ECUIO_ERR_NULL_ARGUMENT &&
             ecuio_register_conditions_callback(NULL, no_conditions, NULL) ==
                 ECUIO_ERR_NULL_ARGUMENT &&
             ecuio_unregister_conditions_callback(NULL, no_conditions, NULL) ==
                 ECUIO_ERR_NULL_ARGUMENT &&
             ecuio_session_get_condition_states(NULL, &state, 1u, &count) ==
                 ECUIO_ERR_NULL_ARGUMENT &&
             ecuio_queue_read_conditions(NULL, &event, 1u, &count, &dropped,
                                         0u) == ECUIO_ERR_NULL_ARGUMENT &&
             c_abi_session_checks(session);
        ecuio_queue_close(queue);
        ecuio_session_destroy(session);
    }
    ecuio_condition_set_free(set);
    return ok ? 0 : 1;
}

