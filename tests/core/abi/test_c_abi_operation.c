#include "ecuio/operation.h"
#include "ecuio/core.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "test_c_abi_parts.h"

static int journal_calls_refuse(void)
{
    ecuio_journal_entry_t entry;
    uint32_t count = 7u;
    uint32_t skipped = 7u;
    int ok =
        ecuio_journal_count(NULL, &count, NULL) == ECUIO_ERR_NULL_ARGUMENT &&
        ecuio_journal_count("", NULL, NULL) == ECUIO_ERR_NULL_ARGUMENT &&
        ecuio_journal_get(NULL, 0, &entry) == ECUIO_ERR_NULL_ARGUMENT &&
        ecuio_journal_get("", 0, NULL) == ECUIO_ERR_NULL_ARGUMENT &&
        ecuio_journal_export(NULL, "", "") == ECUIO_ERR_NULL_ARGUMENT &&
        ecuio_journal_export("", NULL, "") == ECUIO_ERR_NULL_ARGUMENT &&
        ecuio_journal_export("", "", NULL) == ECUIO_ERR_NULL_ARGUMENT;
    ok = ok &&
         ecuio_journal_count("no-such-journal-folder", &count, &skipped) ==
             ECUIO_OK &&
         count == 0u && skipped == 0u;
    memset(&entry, 0, sizeof entry);
    entry.struct_size = sizeof entry - 1u;
    ok = ok && ecuio_journal_get("no-such-journal-folder", 0, &entry) ==
                   ECUIO_ERR_INVALID_ARGUMENT;
    entry.struct_size = sizeof entry;
    ok = ok && ecuio_journal_get("no-such-journal-folder", 0, &entry) ==
                   ECUIO_ERR_INVALID_ARGUMENT;
    ok = ok && ecuio_journal_export("no-such-journal-folder", "../x", "out") ==
                   ECUIO_ERR_INVALID_ARGUMENT;
    return ok;
}

int c_abi_operation(void)
{
    int ok = 1;
    ecuio_operation_request_t request;
    ecuio_operation_state_t state;
    ecuio_module_recovery_t recovery;
    ecuio_operation_code_t code;

    ok = ok && sizeof(ecuio_operation_request_t) == 32u &&
         offsetof(ecuio_operation_request_t, operation) == 4u &&
         offsetof(ecuio_operation_request_t, flags) == 8u &&
         offsetof(ecuio_operation_request_t, candidate) == 12u &&
         offsetof(ecuio_operation_request_t, reserved) == 16u;
    ok = ok && sizeof(ecuio_operation_state_t) == 336u &&
         offsetof(ecuio_operation_state_t, generation) == 4u &&
         offsetof(ecuio_operation_state_t, phase) == 12u &&
         offsetof(ecuio_operation_state_t, end) == 16u &&
         offsetof(ecuio_operation_state_t, step) == 24u &&
         offsetof(ecuio_operation_state_t, nrc) == 28u &&
         offsetof(ecuio_operation_state_t, routine_status) == 29u &&
         offsetof(ecuio_operation_state_t, routine_status_given) == 30u &&
         offsetof(ecuio_operation_state_t, codes) == 31u &&
         sizeof(ecuio_operation_code_t) == 32u &&
         offsetof(ecuio_operation_code_t, rx) == 8u &&
         offsetof(ecuio_operation_code_t, dtc) == 12u &&
         offsetof(ecuio_operation_code_t, outcome) == 16u &&
         offsetof(ecuio_operation_code_t, status) == 20u &&
         ECUIO_OPERATION_CHECK_CODES_CAUSED == 0x8000u &&
         ECUIO_OPERATION_CHECK_CODES_LEFT == 0x10000u &&
         ECUIO_OPERATION_CHECK_CODES_UNREAD == 0x20000u &&
         ECUIO_OPERATION_CHECK_NOT_RESTARTED == 0x40000u &&
         ECUIO_OPERATION_CODE_CLEARED == 1u &&
         ECUIO_OPERATION_CODE_LEFT == 2u &&
         ECUIO_OPERATION_CODE_NO_CONSENT == 3u &&
         ECUIO_OPERATION_CODE_SILENT_AFTER == 4u &&
         ECUIO_OPERATION_CODE_NOT_JUDGED == 5u &&
         ECUIO_OPERATION_CODE_STORED == 6u &&
         ECUIO_OPERATION_MAY_CLEAR_CAUSED == 0x80u &&
         ECUIO_OPERATION_CODE_MODULE_CLEARED == 1u &&
         ECUIO_OPERATION_CODE_CLEAR_UNKNOWN == 2u &&
         ECUIO_OPERATION_CHECK_DFI_CLAIMED == 0x400u &&
         offsetof(ecuio_operation_state_t, bytes_done) == 32u &&
         offsetof(ecuio_operation_state_t, bytes_total) == 40u &&
         offsetof(ecuio_operation_state_t, differ_offset) == 48u &&
         offsetof(ecuio_operation_state_t, name) == 56u &&
         offsetof(ecuio_operation_state_t, words) == 152u &&
         offsetof(ecuio_operation_state_t, volts_mv) == 312u &&
         offsetof(ecuio_operation_state_t, volts_min_mv) == 316u &&
         offsetof(ecuio_operation_state_t, checks) == 320u &&
         offsetof(ecuio_operation_state_t, waiting_ms) == 324u &&
         offsetof(ecuio_operation_state_t, rpm) == 328u &&
         offsetof(ecuio_operation_state_t, kmh) == 330u &&
         offsetof(ecuio_operation_state_t, sectors) == 332u &&
         offsetof(ecuio_operation_state_t, sectors_done) == 334u;
    ok = ok && sizeof(ecuio_module_recovery_t) == 296u &&
         offsetof(ecuio_module_recovery_t, state) == 4u &&
         offsetof(ecuio_module_recovery_t, flags) == 8u &&
         offsetof(ecuio_module_recovery_t, attempts) == 12u &&
         offsetof(ecuio_module_recovery_t, operation) == 16u &&
         offsetof(ecuio_module_recovery_t, sectors) == 20u &&
         offsetof(ecuio_module_recovery_t, sectors_written) == 22u &&
         offsetof(ecuio_module_recovery_t, words) == 24u &&
         offsetof(ecuio_module_recovery_t, image) == 184u &&
         offsetof(ecuio_module_recovery_t, reserved) == 280u &&
         ECUIO_RECOVERY_NONE == 0u && ECUIO_RECOVERY_NEEDED == 1u &&
         ECUIO_RECOVERY_UNREADABLE == 2u && ECUIO_RECOVERY_RECOVERED == 3u &&
         ECUIO_RECOVERY_COPY_PINNED == 1u &&
         ECUIO_RECOVERY_NOTHING_ERASED == 2u && ECUIO_RECOVERY_RESTORE == 4u &&
         ECUIO_RECOVERY_RESTORE_RAW == 8u &&
         ECUIO_RECOVERY_OWN_RESTORE == 0x10u &&
         ECUIO_RECOVERY_FILE_AT_HAND == 0x20u &&
         ECUIO_RECOVERY_SAME_CAR == 0x40u &&
         sizeof(ecuio_recovery_candidate_t) == 664u &&
         offsetof(ecuio_recovery_candidate_t, part) == 472u &&
         offsetof(ecuio_recovery_candidate_t, hardware) == 504u &&
         offsetof(ecuio_recovery_candidate_t, ecu_name) == 536u &&
         offsetof(ecuio_recovery_candidate_t, file) == 568u &&
         offsetof(ecuio_recovery_candidate_t, pins) == 4u &&
         offsetof(ecuio_recovery_candidate_t, utc) == 8u &&
         offsetof(ecuio_recovery_candidate_t, vin) == 16u &&
         offsetof(ecuio_recovery_candidate_t, reserved) == 36u &&
         offsetof(ecuio_recovery_candidate_t, recovery) == 48u &&
         offsetof(ecuio_recovery_candidate_t, fingerprint) == 344u &&
         offsetof(ecuio_recovery_candidate_t, journal) == 376u &&
         ECUIO_OPERATION_RECOVER_CANDIDATE == 0x100u &&
         ECUIO_OPERATION_SAME_CAR == 0x200u;
    ok = ok && sizeof(ecuio_journal_entry_t) == 528u &&
         offsetof(ecuio_journal_entry_t, state) == 4u &&
         offsetof(ecuio_journal_entry_t, flags) == 8u &&
         offsetof(ecuio_journal_entry_t, rx) == 12u &&
         offsetof(ecuio_journal_entry_t, utc) == 16u &&
         offsetof(ecuio_journal_entry_t, ended) == 24u &&
         offsetof(ecuio_journal_entry_t, attempts) == 32u &&
         offsetof(ecuio_journal_entry_t, sectors) == 36u &&
         offsetof(ecuio_journal_entry_t, sectors_written) == 38u &&
         offsetof(ecuio_journal_entry_t, fingerprint) == 40u &&
         offsetof(ecuio_journal_entry_t, vin) == 72u &&
         offsetof(ecuio_journal_entry_t, operation) == 92u &&
         offsetof(ecuio_journal_entry_t, name) == 124u &&
         offsetof(ecuio_journal_entry_t, image) == 220u &&
         offsetof(ecuio_journal_entry_t, part) == 316u &&
         offsetof(ecuio_journal_entry_t, hardware) == 380u &&
         offsetof(ecuio_journal_entry_t, ecu_name) == 444u &&
         offsetof(ecuio_journal_entry_t, reserved) == 508u &&
         ECUIO_JOURNAL_UNFINISHED == 1u && ECUIO_JOURNAL_DONE == 2u &&
         ECUIO_JOURNAL_READY == 3u;
    ok = ok && ECUIO_OPERATION_MAY_UNLOCK == 1u &&
         ECUIO_OPERATION_PARKED == 2u && ECUIO_OPERATION_PHASE_NONE == 0u &&
         ECUIO_OPERATION_PHASE_CHECKING == 1u &&
         ECUIO_OPERATION_PHASE_PRECONDITIONS == 2u &&
         ECUIO_OPERATION_PHASE_UNLOCKING == 3u &&
         ECUIO_OPERATION_PHASE_READING == 4u &&
         ECUIO_OPERATION_PHASE_COMPARING == 5u &&
         ECUIO_OPERATION_PHASE_SAVING == 6u &&
         ECUIO_OPERATION_PHASE_LEAVING == 7u &&
         ECUIO_OPERATION_PHASE_DONE == 8u &&
         ECUIO_OPERATION_PHASE_ERASING == 9u &&
         ECUIO_OPERATION_PHASE_WRITING == 10u &&
         ECUIO_OPERATION_PHASE_VERIFYING == 11u;
    ok = ok && ECUIO_OPERATION_END_NONE == 0u &&
         ECUIO_OPERATION_END_SAVED == 1u &&
         ECUIO_OPERATION_END_CANCELED == 2u &&
         ECUIO_OPERATION_END_REFUSED == 3u &&
         ECUIO_OPERATION_END_NO_ANSWER == 4u &&
         ECUIO_OPERATION_END_DIFFER == 5u &&
         ECUIO_OPERATION_END_IDENTITY_CHANGED == 6u &&
         ECUIO_OPERATION_END_UNLOCK_REFUSED == 7u &&
         ECUIO_OPERATION_END_SESSION_LOST == 8u &&
         ECUIO_OPERATION_END_LINK_LOST == 9u &&
         ECUIO_OPERATION_END_FILE == 10u &&
         ECUIO_OPERATION_END_BAD_REPLY == 11u &&
         ECUIO_OPERATION_END_ENGINE_RUNNING == 12u &&
         ECUIO_OPERATION_END_MOVING == 13u &&
         ECUIO_OPERATION_END_VOLTAGE_LOW == 14u &&
         ECUIO_OPERATION_END_WRITTEN == 16u &&
         ECUIO_OPERATION_END_CHECK_FAILED == 17u &&
         ECUIO_OPERATION_END_RECOVERY_NEEDED == 18u &&
         ECUIO_OPERATION_END_RECOVERED == 19u &&
         ECUIO_OPERATION_END_IDENTITY_UNMATCHED == 20u &&
         ECUIO_OPERATION_END_OUTSIDE_PLAN == 21u &&
         ECUIO_OPERATION_RECOVER == 8u && ECUIO_OPERATION_CHECK_RPM == 1u &&
         ECUIO_OPERATION_CHECK_KMH == 2u && ECUIO_OPERATION_CHECK_VOLTS == 4u &&
         ECUIO_OPERATION_CHECK_VOLTS_FROM_ECU == 8u &&
         ECUIO_OPERATION_CHECK_VOLTS_LOW == 0x10u &&
         ECUIO_OPERATION_CHECK_VOLTS_HIGH == 0x20u &&
         ECUIO_OPERATION_CHECK_NOT_HELD_AWAKE == 0x40u &&
         ECUIO_OPERATION_CHECK_ON_BATTERY == 0x80u &&
         ECUIO_OPERATION_CHECK_VOLTS_SAG == 0x100u &&
         ECUIO_OPERATION_CHECK_IDENT_UNREAD == 0x200u &&
         ECUIO_OPERATION_CHECK_COPY_OTHER_VERSION == 0x800u &&
         ECUIO_OPERATION_CHECK_IDENT_UNCHECKED == 0x1000u &&
         ECUIO_OPERATION_CHECK_IDENT_MATCHED == 0x2000u &&
         ECUIO_OPERATION_RAW_IMAGE == 0x10u &&
         ECUIO_OPERATION_OWN_RESTORE == 0x20u &&
         ECUIO_OPERATION_CHECK_OWN_RESTORE == 0x4000u &&
         ECUIO_OPERATION_BATTERY_SUPPORT == 4u &&
         ECUIO_OPERATION_END_VOLTAGE_HIGH == 15u;
    if (!ok) {
        fprintf(stderr, "c_abi: an operation struct's layout moved\n");
        return 1;
    }

    memset(&request, 0, sizeof request);
    memset(&state, 0, sizeof state);
    request.struct_size = sizeof request;
    state.struct_size = sizeof state;
    ok = ok && ecuio_session_operation_start(NULL, &request, "") ==
                   ECUIO_ERR_NULL_ARGUMENT;
    ok = ok && ecuio_session_operation_restore(NULL, &request, "", "", NULL) ==
                   ECUIO_ERR_NULL_ARGUMENT;
    ok = ok && ecuio_session_operation_flash_file(NULL, &request, "", "x", "",
                                                  NULL, NULL) ==
                   ECUIO_ERR_NULL_ARGUMENT;
    ok = ok && ecuio_session_operation_cancel(NULL) == ECUIO_ERR_NULL_ARGUMENT;
    ok = ok &&
         ecuio_session_operation_cancel_clean(NULL) == ECUIO_ERR_NULL_ARGUMENT;
    ok = ok &&
         ecuio_session_get_operation(NULL, &state) == ECUIO_ERR_NULL_ARGUMENT;
    memset(&code, 0, sizeof code);
    code.struct_size = sizeof code;
    ok = ok && ecuio_session_get_operation_code(NULL, 0, &code) ==
                   ECUIO_ERR_NULL_ARGUMENT;
    memset(&recovery, 0, sizeof recovery);
    recovery.struct_size = sizeof recovery;
    ok = ok && ecuio_session_get_module_recovery(NULL, 0, &recovery) ==
                   ECUIO_ERR_NULL_ARGUMENT;
    ok =
        ok && ecuio_session_journal_folder(NULL, "") == ECUIO_ERR_NULL_ARGUMENT;
    ok = ok && journal_calls_refuse();
    if (!ok) {
        fprintf(stderr, "c_abi: an operation call's refusal moved\n");
        return 1;
    }
    return 0;
}
