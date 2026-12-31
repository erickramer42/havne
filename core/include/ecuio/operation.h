/* File/layer: core/include/ecuio/operation.h | public C ABI, strict C
 * Testing: UNIT: SessionOperationTest (test_core), test_c_abi; HARNESS:
 *          the transports' operation cases
 *
 * An operation run in a session (ADR-0066): one plan of the
 * session's plugin (ecuio/plugin.h's ecuio_plugin_operation), run by core
 * on the session's worker. A dump reads a module's memory once, each
 * block checked, and keeps it as a copy (ecuio/dump.h) in a folder the
 * caller names; a flash writes the plan's images, a restore writes a copy
 * or the person's own image back, and a recovery runs a flash or restore
 * that didn't finish again from its journal.
 *
 * What a run is held to:
 *   - Core makes every request, from the plan the manifest declares and
 *     the consent showed. The plugin's code makes none of them: its own
 *     requests stay the conversation tier's, and it is not asked for one
 *     while a run is under way.
 *   - While a run is under way the session sends the run's requests and
 *     its sessions' keep-alives, nothing else: no reading, no scan, no
 *     identification, no clear.
 *   - Each range is read once. Every reply is held to its request: a
 *     36's counter, each block's exact length, the range's total, the
 *     37's answer. The first that fails ends the run, and nothing is kept.
 *   - The module's identification DIDs are read once, before the first
 *     byte.
 *   - A copy is kept only whole: every byte read, the file read back from
 *     the disk and named by its checksum. Any other
 *     end leaves nothing in the folder.
 *
 * One run for a session at a time. The state is polled: no callback.
 */

#ifndef ECUIO_OPERATION_H
#define ECUIO_OPERATION_H

#include "ecuio/core.h"
#include "ecuio/dump.h"

#include <stddef.h>
#include <stdint.h>

#if defined(__cplusplus)
extern "C" {
#endif

/* A request's flags */
/* The user confirmed this run with its unlock attempts and their lockout
 * risk (the plan's unlock_sessions): core may ask the module for a seed.
 * Without it a locked level refuses the start. */
#define ECUIO_OPERATION_MAY_UNLOCK 0x1u
/* The person confirmed the vehicle parked: ignition on, engine off by the
 * key, in P or neutral with the parking brake on. A write needs it; a dump
 * without it warns (ECUIO_OPERATION_CHECK_NOT_PARKED). */
#define ECUIO_OPERATION_PARKED 0x2u
/* The person confirmed battery support: a charger in its power-supply
 * mode. Since v0.9.1 a write without it still starts and warns
 * (ECUIO_OPERATION_CHECK_NO_BATTERY_SUPPORT); core reads the flag only to
 * leave that warning out. */
#define ECUIO_OPERATION_BATTERY_SUPPORT 0x4u
/* The person confirmed a recovery: a flash's start with no copy */
#define ECUIO_OPERATION_RECOVER 0x8u
/* A restore's image is a file by its path: the plan's ranges end to end */
#define ECUIO_OPERATION_RAW_IMAGE 0x10u
/* The person holds a restore of the module, journaled for its recovery */
#define ECUIO_OPERATION_OWN_RESTORE 0x20u
/* The person confirmed the plan's closing clear of trouble codes */
#define ECUIO_OPERATION_MAY_CLEAR 0x40u
/* The person confirmed clearing whole each module where the run set a code */
#define ECUIO_OPERATION_MAY_CLEAR_CAUSED 0x80u
#define ECUIO_OPERATION_RECOVER_CANDIDATE 0x100u
/* trap: the person's word stands in for a silent or unpinned id, never a differing one */
#define ECUIO_OPERATION_SAME_CAR 0x200u

/* A run's phase: closed, append-only */
#define ECUIO_OPERATION_PHASE_NONE          0u /* no run was started */
#define ECUIO_OPERATION_PHASE_CHECKING      1u /* handed over, not yet begun */
#define ECUIO_OPERATION_PHASE_PRECONDITIONS 2u /* the checks before a run */
#define ECUIO_OPERATION_PHASE_UNLOCKING     3u /* the session and the level */
#define ECUIO_OPERATION_PHASE_READING       4u /* a range read */
#define ECUIO_OPERATION_PHASE_COMPARING     5u /* unused: a dump reads once */
#define ECUIO_OPERATION_PHASE_SAVING        6u /* the copy is sealed */
#define ECUIO_OPERATION_PHASE_LEAVING       7u /* the session is left */
#define ECUIO_OPERATION_PHASE_DONE          8u /* end says how */
#define ECUIO_OPERATION_PHASE_ERASING       9u /* a flash's sector erased */
#define ECUIO_OPERATION_PHASE_WRITING       10u
#define ECUIO_OPERATION_PHASE_VERIFYING     11u /* the module's own check */
#define ECUIO_OPERATION_PHASE_IGNITION_OFF  12u

/* How a run ended: closed, append-only. Only SAVED keeps a copy.
 *   NONE              it runs, or none was started
 *   SAVED             name is the copy's
 *   CANCELED          the caller's cancel, or the close
 *   REFUSED           the module refused: nrc is its code
 *   NO_ANSWER         a request went unanswered
 *   DIFFER            unused: a dump reads once
 *   IDENTITY_CHANGED  unused since v0.9.1: identification is read once,
 *                     before
 *   UNLOCK_REFUSED    the level stayed locked
 *   SESSION_LOST      the module left its session
 *   LINK_LOST         a request could not be sent
 *   FILE              the copy could not be written
 *   BAD_REPLY         a reply of the wrong shape: words name a block's
 *                     offset and its counter or length
 *   ENGINE_RUNNING    rpm says how fast; nothing past the checks was sent
 *   MOVING            kmh says how fast; nothing past the checks was sent
 *   VOLTAGE_LOW       a write's battery under 11.5 V at its start, or no
 *                     reading
 *   VOLTAGE_HIGH      a write's battery above 16.0 V at its start */
#define ECUIO_OPERATION_END_NONE             0u
#define ECUIO_OPERATION_END_SAVED            1u
#define ECUIO_OPERATION_END_CANCELED         2u
#define ECUIO_OPERATION_END_REFUSED          3u
#define ECUIO_OPERATION_END_NO_ANSWER        4u
#define ECUIO_OPERATION_END_DIFFER           5u
#define ECUIO_OPERATION_END_IDENTITY_CHANGED 6u
#define ECUIO_OPERATION_END_UNLOCK_REFUSED   7u
#define ECUIO_OPERATION_END_SESSION_LOST     8u
#define ECUIO_OPERATION_END_LINK_LOST        9u
#define ECUIO_OPERATION_END_FILE             10u
#define ECUIO_OPERATION_END_BAD_REPLY        11u
#define ECUIO_OPERATION_END_ENGINE_RUNNING   12u
#define ECUIO_OPERATION_END_MOVING           13u
#define ECUIO_OPERATION_END_VOLTAGE_LOW      14u
#define ECUIO_OPERATION_END_VOLTAGE_HIGH     15u
/* trap: WRITTEN, every sector written, read back only with CHECK_READ_BACK;
 * CHECK_FAILED and RECOVERY_NEEDED, the module's memory may be partly
 * written and it needs the flash again before it runs */
#define ECUIO_OPERATION_END_WRITTEN         16u
#define ECUIO_OPERATION_END_CHECK_FAILED    17u
#define ECUIO_OPERATION_END_RECOVERY_NEEDED 18u
#define ECUIO_OPERATION_END_RECOVERED       19u
/* Before the floor: not the copy's module, or unmatched on a car's bus */
#define ECUIO_OPERATION_END_IDENTITY_UNMATCHED 20u
#define ECUIO_OPERATION_END_OUTSIDE_PLAN       21u

/* A state's checks: what the run has read */
#define ECUIO_OPERATION_CHECK_RPM 0x1u /* rpm holds the engine's answer */
#define ECUIO_OPERATION_CHECK_KMH 0x2u /* kmh holds the vehicle's answer */
#define ECUIO_OPERATION_CHECK_VOLTS 0x4u /* volts_mv and volts_min_mv hold */
#define ECUIO_OPERATION_CHECK_VOLTS_FROM_ECU 0x8u  /* the engine module's */
#define ECUIO_OPERATION_CHECK_VOLTS_LOW      0x10u /* a warning at the start */
#define ECUIO_OPERATION_CHECK_VOLTS_HIGH     0x20u /* a warning */
#define ECUIO_OPERATION_CHECK_NOT_HELD_AWAKE 0x40u /* the host may sleep */
#define ECUIO_OPERATION_CHECK_ON_BATTERY     0x80u /* the host is off mains */
#define ECUIO_OPERATION_CHECK_VOLTS_SAG                                        \
    0x100u /* a dump's warning: under
                                                       11.0 V during it */
#define ECUIO_OPERATION_CHECK_IDENT_UNREAD 0x200u /* unused since v0.9.1 */
#define ECUIO_OPERATION_CHECK_DFI_CLAIMED  0x400u /* what is sent isn't plain */
#define ECUIO_OPERATION_CHECK_COPY_OTHER_VERSION 0x800u /* another plugin's */
#define ECUIO_OPERATION_CHECK_IDENT_UNCHECKED 0x1000u /* not as this module's */
#define ECUIO_OPERATION_CHECK_IDENT_MATCHED   0x2000u /* the module's ids */
#define ECUIO_OPERATION_CHECK_OWN_RESTORE     0x4000u
#define ECUIO_OPERATION_CHECK_CODES_CAUSED    0x8000u
#define ECUIO_OPERATION_CHECK_CODES_LEFT      0x10000u
#define ECUIO_OPERATION_CHECK_CODES_UNREAD    0x20000u
#define ECUIO_OPERATION_CHECK_NOT_RESTARTED   0x40000u /* unused since v0.9.1 */
/* A dump's warnings, with the run going on: the person's parked word was
 * not given; the vehicle answered over 0 km/h */
#define ECUIO_OPERATION_CHECK_NOT_PARKED 0x80000u
#define ECUIO_OPERATION_CHECK_MOVING     0x100000u
/* A write's warning: no battery support confirmed */
#define ECUIO_OPERATION_CHECK_NO_BATTERY_SUPPORT 0x200000u
#define ECUIO_OPERATION_CHECK_READ_BACK          0x400000u
#define ECUIO_OPERATION_CHECK_ERASED 0x800000u
#define ECUIO_OPERATION_CHECK_WROTE  0x1000000u
/* trap: read live, not from the last step: set while _cancel_clean refuses */
#define ECUIO_OPERATION_CHECK_PAST_FLOOR 0x2000000u
#define ECUIO_OPERATION_CHECK_ENGINE_UNCONFIRMED 0x4000000u

#define ECUIO_OPERATION_CODE_CLEARED      1u
#define ECUIO_OPERATION_CODE_LEFT         2u
#define ECUIO_OPERATION_CODE_NO_CONSENT   3u
#define ECUIO_OPERATION_CODE_SILENT_AFTER 4u
#define ECUIO_OPERATION_CODE_NOT_JUDGED   5u
#define ECUIO_OPERATION_CODE_STORED       6u

#define ECUIO_OPERATION_CODE_MODULE_CLEARED 0x1u
#define ECUIO_OPERATION_CODE_CLEAR_UNKNOWN  0x2u
#define ECUIO_OPERATION_CODE_SET_AGAIN      0x4u

typedef struct ecuio_operation_request {
    uint32_t struct_size; /* the caller's sizeof, at least this one's */
    uint32_t operation;   /* its index among the session's plugin's
                             (ecuio_plugin_operation) */
    uint32_t flags;       /* ECUIO_OPERATION_* */
    uint32_t candidate;
    uint32_t reserved[4];
} ecuio_operation_request_t;

typedef struct ecuio_operation_state {
    uint32_t struct_size;   /* the caller's sizeof, at least this one's */
    uint32_t generation;    /* rises at each start: 0 before the first */
    uint32_t operation;     /* the request's */
    uint32_t phase;         /* ECUIO_OPERATION_PHASE_* */
    uint32_t end;           /* ECUIO_OPERATION_END_*; NONE while it runs */
    uint32_t pass;          /* 1 while a range is read, else 0 */
    uint32_t step;          /* the plan's step under way, or where it ended */
    uint8_t nrc;            /* END_REFUSED, END_UNLOCK_REFUSED: the module's
                               code, 0 for none */
    uint8_t routine_status; /* the helper's start's status byte */
    uint8_t routine_status_given; /* 1 when its answer carried one */
    uint8_t codes;
    uint64_t bytes_done;    /* handed over so far */
    uint64_t bytes_total;   /* the image's */
    uint64_t differ_offset; /* unused: 0 */
    char name[ECUIO_DUMP_NAME_MAX]; /* END_SAVED: the copy's name in the
                                       request's folder; else "" */
    char words[160];      /* why it ended, for a person; "" while it runs
                             and for END_SAVED. No path. */
    uint32_t volts_mv;
    uint32_t volts_min_mv;
    uint32_t checks; /* ECUIO_OPERATION_CHECK_* */
    uint32_t waiting_ms;
    uint16_t rpm;
    uint16_t kmh;
    uint16_t sectors;      /* a flash's sectors to write */
    uint16_t sectors_done; /* and those written whole */
} ecuio_operation_state_t;

typedef struct ecuio_operation_code {
    uint32_t struct_size;
    uint32_t flags;
    uint32_t rx;
    uint32_t dtc;
    uint32_t outcome;
    uint32_t status;
    uint32_t reserved[2];
} ecuio_operation_code_t;

#if defined(__cplusplus)
static_assert(sizeof(ecuio_operation_code_t) == 32,
              "ecuio_operation_code_t size is ABI");
static_assert(offsetof(ecuio_operation_code_t, outcome) == 16,
              "operation code outcome offset is ABI");
static_assert(offsetof(ecuio_operation_code_t, status) == 20,
              "operation code status offset is ABI");
static_assert(offsetof(ecuio_operation_state_t, codes) == 31,
              "operation state codes offset is ABI");
static_assert(sizeof(ecuio_operation_request_t) == 32,
              "ecuio_operation_request_t size is ABI");
static_assert(sizeof(ecuio_operation_state_t) == 336,
              "ecuio_operation_state_t size is ABI");
static_assert(offsetof(ecuio_operation_state_t, nrc) == 28,
              "operation state nrc offset is ABI");
static_assert(offsetof(ecuio_operation_state_t, bytes_done) == 32,
              "operation state bytes_done offset is ABI");
static_assert(offsetof(ecuio_operation_state_t, differ_offset) == 48,
              "operation state differ_offset offset is ABI");
static_assert(offsetof(ecuio_operation_state_t, name) == 56,
              "operation state name offset is ABI");
static_assert(offsetof(ecuio_operation_state_t, words) == 152,
              "operation state words offset is ABI");
static_assert(offsetof(ecuio_operation_state_t, volts_mv) == 312,
              "operation state volts_mv offset is ABI");
static_assert(offsetof(ecuio_operation_state_t, waiting_ms) == 324,
              "operation state waiting_ms offset is ABI");
static_assert(offsetof(ecuio_operation_state_t, rpm) == 328,
              "operation state rpm offset is ABI");
static_assert(offsetof(ecuio_operation_state_t, sectors) == 332,
              "operation state sectors offset is ABI");
#endif

#define ECUIO_RECOVERY_NONE       0u
#define ECUIO_RECOVERY_NEEDED     1u
#define ECUIO_RECOVERY_UNREADABLE 2u
#define ECUIO_RECOVERY_RECOVERED  3u

#define ECUIO_RECOVERY_COPY_PINNED    0x1u /* unused: a flash takes no copy */
#define ECUIO_RECOVERY_NOTHING_ERASED 0x2u /* no erase was marked sent */
#define ECUIO_RECOVERY_RESTORE        0x4u /* the journal is a restore's */
#define ECUIO_RECOVERY_RESTORE_RAW    0x8u /* of a raw image, by its SHA-256 */
#define ECUIO_RECOVERY_OWN_RESTORE 0x10u /* the person's own, by its SHA-256 */
#define ECUIO_RECOVERY_FILE_AT_HAND 0x20u /* the flash's file can go again */
/* trap: set, the recovery or a flash over it goes on only on the person's SAME_CAR */
#define ECUIO_RECOVERY_SAME_CAR 0x40u

typedef struct ecuio_module_recovery {
    uint32_t struct_size;
    uint32_t state;
    uint32_t flags;
    uint32_t attempts;  /* recoveries started, kept in the journal */
    uint32_t operation; /* the plan's index, UINT32_MAX for none */
    uint16_t sectors;
    uint16_t sectors_written;
    char words[160]; /* no path */
    char image[ECUIO_DUMP_NAME_MAX]; /* the copy's name, a file's SHA-256 */
    uint32_t reserved[4];
} ecuio_module_recovery_t;

#if defined(__cplusplus)
static_assert(sizeof(ecuio_module_recovery_t) == 296,
              "ecuio_module_recovery_t size is ABI");
static_assert(offsetof(ecuio_module_recovery_t, image) == 184,
              "module recovery image offset is ABI");
static_assert(offsetof(ecuio_module_recovery_t, reserved) == 280,
              "module recovery reserved offset is ABI");
static_assert(offsetof(ecuio_module_recovery_t, sectors) == 20,
              "module recovery sectors offset is ABI");
static_assert(offsetof(ecuio_module_recovery_t, words) == 24,
              "module recovery words offset is ABI");
#endif

ecuio_status_t ecuio_session_journal_folder(ecuio_session_t* session,
                                            const char* folder_utf8);

/* INVALID_ARGUMENT, nothing written, for a short struct_size or a channel
 * past the modules; readable after close */
ecuio_status_t ecuio_session_get_module_recovery(const ecuio_session_t* session,
                                                 uint32_t channel,
                                                 ecuio_module_recovery_t* out);

typedef struct ecuio_recovery_candidate {
    uint32_t struct_size;
    uint32_t pins;
    int64_t utc;
    char vin[20];
    uint32_t reserved[3];
    ecuio_module_recovery_t recovery;
    uint8_t fingerprint[32];
    char journal[ECUIO_DUMP_NAME_MAX];
    char part[32];
    char hardware[32];
    char ecu_name[32];
    /* trap: what the recovery writes; empty is the plan's image */
    char file[ECUIO_DUMP_NAME_MAX];
} ecuio_recovery_candidate_t;

#if defined(__cplusplus)
static_assert(sizeof(ecuio_recovery_candidate_t) == 664,
              "ecuio_recovery_candidate_t size is ABI");
static_assert(offsetof(ecuio_recovery_candidate_t, part) == 472,
              "recovery candidate part offset is ABI");
static_assert(offsetof(ecuio_recovery_candidate_t, file) == 568,
              "recovery candidate file offset is ABI");
static_assert(offsetof(ecuio_recovery_candidate_t, vin) == 16,
              "recovery candidate vin offset is ABI");
static_assert(offsetof(ecuio_recovery_candidate_t, recovery) == 48,
              "recovery candidate recovery offset is ABI");
static_assert(offsetof(ecuio_recovery_candidate_t, journal) == 376,
              "recovery candidate journal offset is ABI");
#endif

ecuio_status_t
ecuio_session_get_recovery_candidate(const ecuio_session_t* session,
                                     uint32_t channel, uint32_t index,
                                     ecuio_recovery_candidate_t* out);

#define ECUIO_JOURNAL_UNFINISHED 1u
#define ECUIO_JOURNAL_DONE       2u
#define ECUIO_JOURNAL_READY      3u

typedef struct ecuio_journal_entry {
    uint32_t struct_size;
    uint32_t state;
    uint32_t flags;
    uint32_t rx;
    int64_t utc;
    int64_t ended;
    uint32_t attempts;
    uint16_t sectors;
    uint16_t sectors_written;
    uint8_t fingerprint[32];
    char vin[20];
    char operation[32];
    char name[ECUIO_DUMP_NAME_MAX];
    char image[ECUIO_DUMP_NAME_MAX];
    char part[ECUIO_IDENTITY_TEXT_LEN];
    char hardware[ECUIO_IDENTITY_TEXT_LEN];
    char ecu_name[ECUIO_IDENTITY_TEXT_LEN];
    uint32_t reserved[5];
} ecuio_journal_entry_t;

#if defined(__cplusplus)
static_assert(sizeof(ecuio_journal_entry_t) == 528,
              "ecuio_journal_entry_t size is ABI");
static_assert(offsetof(ecuio_journal_entry_t, fingerprint) == 40,
              "journal entry fingerprint offset is ABI");
static_assert(offsetof(ecuio_journal_entry_t, name) == 124,
              "journal entry name offset is ABI");
static_assert(offsetof(ecuio_journal_entry_t, reserved) == 508,
              "journal entry reserved offset is ABI");
#endif

ecuio_status_t ecuio_journal_count(const char* folder_utf8, uint32_t* count,
                                   uint32_t* skipped);
ecuio_status_t ecuio_journal_get(const char* folder_utf8, uint32_t index,
                                 ecuio_journal_entry_t* out);

ecuio_status_t ecuio_journal_export(const char* folder_utf8,
                                    const char* name_utf8,
                                    const char* dest_folder_utf8);

/*
 * Starts the run of request->operation on a started session, the copy to
 * go to folder_utf8 (an existing folder; the copy's name is core's). The
 * call checks everything that needs no request, makes the copy's
 * unfinished file, and hands the run to the session's worker: OK means it
 * was handed over, and ecuio_session_get_operation says how it goes.
 *
 *   ECUIO_ERR_NULL_ARGUMENT: a NULL session, request or folder.
 *   ECUIO_ERR_SESSION_CLOSED: the session was closed.
 *   ECUIO_ERR_INVALID_ARGUMENT, with words: a struct_size smaller than
 *     the struct, an unknown flag, a reserved word not zero, no
 *     ECUIO_OPERATION_PARKED on a write; a session not
 *     started; no such operation, or a session whose plugin declares
 *     none; a transport that asks nothing (mock://, replay://, a
 *     listening session); the plan's module not one this session talks
 *     to, or its code not talking; a request of the plan longer than the
 *     adapter sends ("... doesn't fit one request on this adapter"); the
 *     plan's level locked and no ECUIO_OPERATION_MAY_UNLOCK ("unlock
 *     level NN first"); an unlock under way.
 *   ECUIO_ERR_CONSENT_REQUIRED: no consent was given to the plugin.
 *   A write-class plan also: ECUIO_ERR_NOT_IMPLEMENTED on an adapter that
 *     reads no battery voltage. The keep-awake hold refused, the host's
 *     battery low and a missing battery support warn in the state's
 *     checks.
 *   ECUIO_ERR_IN_USE: a run is under way in this session.
 *   ECUIO_ERR_TOO_SOON, with words: the level's delay after a refused key
 *     runs, or the module's identity is still being read.
 *   ECUIO_ERR_LOAD_FAILED, with words (no path): the folder can't take
 *     the copy's file, or the attempt's mark can't be saved.
 *   ECUIO_ERR_OUT_OF_MEMORY.
 *
 * A refusal leaves nothing: no file, no thread, no mark, the session as
 * it was. With ECUIO_OPERATION_MAY_UNLOCK and the level locked, the
 * attempt's mark is saved in the security store before the call returns,
 * as ecuio_session_security_unlock saves it; a refused key ends the run,
 * counts once and is never tried again.
 */
ecuio_status_t
ecuio_session_operation_start(ecuio_session_t* session,
                              const ecuio_operation_request_t* request,
                              const char* folder_utf8);

/*
 * A flash's start, as ecuio_session_operation_start's. Every sector of
 * the plan is written, so a flash takes no copy of the module; its
 * confirm shows the own-restore line (ECUIO_CONSENT_LINE_OWN_RESTORE), and a
 * restore of the person's own is optional. ECUIO_OPERATION_OWN_RESTORE
 * journals that they hold one, and a flash without it records none; with
 * ECUIO_OPERATION_RAW_IMAGE too, copy_utf8 names that restore's file by
 * its path, the plan's images in size, its SHA-256 journaled.
 * ECUIO_OPERATION_RAW_IMAGE without ECUIO_OPERATION_OWN_RESTORE is
 * ECUIO_ERR_INVALID_ARGUMENT, named file or not; otherwise copy_utf8 stays
 * in the call and must be NULL: a name with ECUIO_OPERATION_OWN_RESTORE
 * alone or with neither flag is refused ECUIO_ERR_NOT_IMPLEMENTED, with
 * words.
 * The journal (<reply ID>.havnejournal) is written in the folder before
 * the call returns: the module's, with the file being flashed (a raw file
 * by its path and SHA-256) and how far the write got. The hardware ids the
 * run reads from the module before the floor go in the journal; a
 * recovery holds the module to those the plan says its bootloader answers.
 * Beside the start's refusals:
 *   ECUIO_ERR_INVALID_ARGUMENT, with words: a file for a plan that is no
 *     flash, or not the images' size; ECUIO_OPERATION_RAW_IMAGE without
 *     ECUIO_OPERATION_OWN_RESTORE, or with it and no file named; a
 *     transport whose writes can't carry the flash's requests.
 *   ECUIO_ERR_NOT_IMPLEMENTED, with words: a name without the own-restore
 *     raw pair.
 *   ECUIO_ERR_LOAD_FAILED, with words: the journal can't be written.
 */
/* trap: a flash over a part-written module runs as its journal's recovery */
/* trap: IN_USE: an unreadable journal, or another session's claim */
ecuio_status_t ecuio_session_operation_start_from(
    ecuio_session_t* session, const ecuio_operation_request_t* request,
    const char* folder_utf8, const char* copy_utf8);
/* ECUIO_OPERATION_RECOVER: the folder's journal of the module must name
 * this plugin and plan; the run sends the plan's images. Where they are
 * what the journal's flash was writing, it goes over every sector the
 * journal names (overwrite-safe: those not yet written); where the journal
 * is a restore's, over every sector of the plan. Only
 * ECUIO_OPERATION_END_RECOVERED lifts the hold */
/* trap: a format 4 flash's recovery with no image writes its journal's file */

/*
 * A restore: a flash plan that declares "restore" writes image_utf8 back
 * through the flash's run, in place of its images. image_utf8 names a copy
 * in the folder, or with ECUIO_OPERATION_RAW_IMAGE a file by its path;
 * every sector of the plan is written. current_utf8 stays in the call
 * and must be NULL: a name is refused ECUIO_ERR_NOT_IMPLEMENTED, with
 * words. Beside start_from's refusals, INVALID_ARGUMENT with words for a plan
 * that doesn't restore, a copy that isn't the plan's or the plugin's, a
 * raw image of another size; NOT_IMPLEMENTED on a bus
 * a car may be on while the image's module can't be checked. With
 * ECUIO_OPERATION_RECOVER, from any flash plan, the
 * person is never held to the file that failed: the journal's own image
 * goes again as a flash's recovery does (with ECUIO_OPERATION_RAW_IMAGE an
 * empty image_utf8 is the journal's file at the path it recorded, refused
 * when it is gone or its SHA-256 changed), the own restore file the flash
 * journaled goes over every sector the journal names, and any other copy or
 * raw file goes over every sector of the plan. A copy with a hardware id
 * other than the module's journaled one is refused; a file that can't be
 * held to those ids (a raw file, a copy that shares none) is written on
 * any bus with ECUIO_OPERATION_CHECK_IDENT_UNCHECKED set, the recovery's
 * confirmation being the person's.
 */
ecuio_status_t ecuio_session_operation_restore(
    ecuio_session_t* session, const ecuio_operation_request_t* request,
    const char* folder_utf8, const char* image_utf8, const char* current_utf8);

/* trap: a file of another size or SHA-256 is refused before anything goes */
ecuio_status_t ecuio_session_operation_flash_file(
    ecuio_session_t* session, const ecuio_operation_request_t* request,
    const char* folder_utf8, const char* path_utf8, const char* sha256_hex,
    const char* own_path_utf8, const char* own_sha256_hex);

/*
 * Asks the run under way to stop. It ends CANCELED once the request that
 * is out has ended; a transfer the module holds open is closed first.
 * Nothing is kept. OK with no run under way too: the call is a request,
 * and the state says what became of the run. ECUIO_ERR_NULL_ARGUMENT for
 * a NULL session.
 */
/* trap: from a flash's first erase to a whole write: ECUIO_ERR_IN_USE */
/* trap: asked while a start call is running on another thread, it is that start's: the run it arms ends CANCELED with nothing entered, a refused start drops it, and no later start sees it */
ecuio_status_t ecuio_session_operation_cancel(ecuio_session_t* session);
/* As _cancel, refused once a flash's first erase has gone: ECUIO_ERR_IN_USE */
ecuio_status_t ecuio_session_operation_cancel_clean(ecuio_session_t* session);

/*
 * The run's state into out: the one under way, else the last one's end,
 * which stays readable after the session's close (a close ends a run
 * CANCELED and keeps nothing). ECUIO_ERR_NULL_ARGUMENT for a NULL
 * argument; ECUIO_ERR_INVALID_ARGUMENT, nothing written, for a
 * struct_size smaller than the struct; this core's struct_size is written
 * back.
 */
ecuio_status_t ecuio_session_get_operation(const ecuio_session_t* session,
                                           ecuio_operation_state_t* out);

ecuio_status_t ecuio_session_get_operation_code(const ecuio_session_t* session,
                                                uint32_t index,
                                                ecuio_operation_code_t* out);

#if defined(__cplusplus)
}
#endif

#endif /* ECUIO_OPERATION_H */
