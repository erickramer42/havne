// File/layer: core/include/ecuio/recording.h | C ABI, public interface
// Testing: HARNESS: RecorderTest (test_core): the writer against the mock
//          and the replay fixture, the seams in internal.h; UNIT:
//          RecordingTest, ConditionRecordingTest, ArmedRecorderTest
//          (test_core); c_abi
//          (test_c_abi): the header as strict C and the structs' layout
#ifndef ECUIO_RECORDING_H
#define ECUIO_RECORDING_H
#include "ecuio/core.h" /* ecuio_status_t, ecuio_session_t */
#include "ecuio/signals.h" /* ecuio_enum_entry_t, ecuio_signal_file_t */
#include <stddef.h>
#include <stdint.h>

#define ECUIO_REC_FRAMES     "frames.csv"
#define ECUIO_REC_SIGNALS    "signals.csv"
#define ECUIO_REC_EVENTS     "events.log"
#define ECUIO_REC_MARKERS    "markers.csv"
#define ECUIO_REC_LATENCY    "latency.csv"
#define ECUIO_REC_PROFILE    "signals.json"
#define ECUIO_REC_CONDITIONS "conditions.json"
#ifdef __cplusplus
extern "C" {
#endif

/*
 * Recordings (ADR-0049): a recorder is a handle of its own, opened by the
 * caller once ecuio_session_create has succeeded and attached to the
 * session before ecuio_session_start. The session's worker copies each
 * frame and its decoded values into a ring; the recorder's writer thread
 * drains it into one folder: frames.csv, signals.csv, events.log,
 * latency.csv when the session times requests, markers.csv once marked.
 * A full ring drops records and counts them; it never blocks the worker.
 *
 * A session with a set of conditions attached (ecuio/conditions.h,
 * ADR-0063) gives its recording the set and its events: conditions.json
 * (the set's bytes) and a "conditions" header line with their SHA-256 in
 * events.log, a "cond" line for each event (key, state, flags, value,
 * term, host_us, t_us), a "held" line for each condition already ON when
 * a recording begins after the set has judged frames, and a markers.csv
 * row at each firing of a condition with mark. A frame the ring has no
 * room for leaves its events in a carry of 256 that goes in ahead of the
 * next record; events past it are counted (conditions_lost) and said in a
 * drop line.
 *
 * The recorder outlives its session: ecuio_session_destroy detaches it,
 * and notes and marks are taken until ecuio_recorder_close, so a
 * recording brackets the caller's whole teardown.
 */

typedef struct ecuio_recorder ecuio_recorder_t; /* opaque */

/*
 * ecuio_record_options_t.flags: an armed recorder (ADR-0063).
 * It writes nothing until a condition with record turns ON: the ring
 * holds every record as its pre-roll and lets go of those older than the
 * longest before among the set's conditions, or its oldest once it is
 * three quarters full (a shorter pre-roll, counted in preroll_short, as
 * is a window it let go whole before its firing was read).
 * Each window is a folder of its own, a whole recording with its zero
 * at its first record, from the firing condition's before ahead of it to
 * after past the last record condition turning OFF or STALE; a firing
 * inside that time carries the window on, and a window's start never
 * moves back once its folder is made. Its header is a recording begun
 * mid-session's (the focus and the link's state at the window's start),
 * with "trigger  <key>,<before> ms" for the condition that opened it,
 * and its first lines are a held cond line for each condition ON there.
 * A window's folder is named as a recording's, but the later windows
 * of one second take -000002, -000003 and on, so the names sort as the
 * windows opened. Notes and marks go into the window their time falls
 * in, and nowhere outside one. A condition reads STALE as OFF here, so a signal that
 * stops answering never holds a window open.
 */
#define ECUIO_RECORD_ARMED 0x1u

/* Options for ecuio_recorder_open. Pointers last (as ecuio_value_t has
 * them), so every other offset is the same on every pointer width. */
typedef struct ecuio_record_options {
    uint32_t ring_bytes; /* 0 for the default, 4 MiB */
    uint32_t note_lines; /* 0 for the default, 256 */
    uint32_t header_line_count;
    uint32_t flags;                  /* ECUIO_RECORD_ARMED or zero */
    uint64_t reserved[4];            /* zero; ABI growth space */
    const char* root_utf8;           /* the folder recordings go in */
    const char* label_utf8;          /* NULL or "" for none */
    const char* const* header_lines; /* the caller's header lines */
} ecuio_record_options_t;

#if defined(__cplusplus)
static_assert(offsetof(ecuio_record_options_t, reserved) == 16,
              "record options reserved offset is ABI");
static_assert(offsetof(ecuio_record_options_t, root_utf8) == 48,
              "record options root offset is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(offsetof(ecuio_record_options_t, reserved) == 16,
               "record options reserved offset is ABI");
_Static_assert(offsetof(ecuio_record_options_t, root_utf8) == 48,
               "record options root offset is ABI");
#endif

/* ecuio_recorder_state_t.state; append-only */
#define ECUIO_RECORDING_ACTIVE   1u /* writing */
#define ECUIO_RECORDING_DETACHED 2u /* its session destroyed; notes go on */
#define ECUIO_RECORDING_FAILED   3u /* a write failed; reason says why */
#define ECUIO_RECORDING_ARMED    4u /* armed and between windows: nothing
                                       being written (ACTIVE while one is) */

#define ECUIO_RECORDING_REASON_LEN 128

/* ecuio_recorder_state_t.flags; append-only */
#define ECUIO_RECORDER_DRAINED 0x1u /* its session detached and the writer
                                       has taken every record it put: the
                                       counts are final but for the close's
                                       own lines */

typedef struct ecuio_recorder_state {
    uint32_t state;                          /* ECUIO_RECORDING_* */
    uint32_t flags;                          /* ECUIO_RECORDER_DRAINED */
    uint64_t frame_rows;                     /* rows written to frames.csv */
    uint64_t value_rows;                     /* rows written to signals.csv */
    uint64_t records_dropped;                /* the ring was full */
    uint64_t notes_dropped;                  /* the note queue was full */
    char reason[ECUIO_RECORDING_REASON_LEN]; /* the OS's reason for
                                                      FAILED, no path */
    uint64_t conditions_lost;                /* condition events the ring
                                                and its carry had no room
                                                for (a drop line says so);
                                                0 without a set */
    uint32_t windows;                        /* an armed recorder's windows
                                                opened so far */
    uint32_t preroll_short;                  /* windows whose pre-roll a
                                                full ring cut, and those it
                                                let go whole (no folder) */
    uint64_t frames_passed;                  /* an armed recorder's frames
                                                read and let go outside
                                                every window */
    uint64_t reserved[1];                    /* zero; ABI growth space */
} ecuio_recorder_state_t;

#if defined(__cplusplus)
static_assert(sizeof(ecuio_recorder_state_t) == 200,
              "ecuio_recorder_state_t size is ABI");
static_assert(offsetof(ecuio_recorder_state_t, windows) == 176,
              "recorder state windows offset is ABI");
static_assert(offsetof(ecuio_recorder_state_t, frames_passed) == 184,
              "recorder state frames_passed offset is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(ecuio_recorder_state_t) == 200,
               "ecuio_recorder_state_t size is ABI");
_Static_assert(offsetof(ecuio_recorder_state_t, windows) == 176,
               "recorder state windows offset is ABI");
_Static_assert(offsetof(ecuio_recorder_state_t, frames_passed) == 184,
               "recorder state frames_passed offset is ABI");
#endif

/*
 * Creates <root>/<yyyyMMdd-HHmmss>[-n][ <label>]/ (the label reduced to
 * ASCII letters and digits, space, '-', '_', '.' and any character past
 * ASCII, runs of spaces made one, at most 40 characters, with no dot or
 * space at its end, which Windows refuses; the next -n when the name is
 * taken, never checked first), creates frames.csv, signals.csv and
 * events.log in it and starts the writer thread. Nothing is written
 * into them until a session attaches. With ECUIO_RECORD_ARMED it creates
 * only the root: each window's folder takes the same name from the
 * window's start, made when the window opens. *out is
 * NULL on every failure. ECUIO_OK; ECUIO_ERR_NULL_ARGUMENT for a NULL
 * options, root or out; ECUIO_ERR_INVALID_ARGUMENT for a flag other than
 * ECUIO_RECORD_ARMED or nonzero reserved; ECUIO_ERR_RECORDING_FAILED
 * when the folder or its files can't be created or the writer thread
 * can't start, with ecuio_last_error_detail naming the cause, never the
 * path; ECUIO_ERR_OUT_OF_MEMORY when an allocation fails. A failure
 * after the folder was made removes the files the open made and then
 * the folder, when that leaves it empty.
 */
ecuio_status_t ecuio_recorder_open(const ecuio_record_options_t* options,
                                   ecuio_recorder_t** out);

/*
 * The signal file that will decode the session (ADR-0051),
 * given before ecuio_session_record: attach checks that its set is the
 * session's, and the recording holds a copy of the file's bytes as
 * signals.json, its SHA-256 on events.log's header (the "signal file"
 * line of format 3 or later), so a replay loading that copy decodes the same
 * values. file must outlive the call only. ECUIO_ERR_NULL_ARGUMENT for a
 * NULL recorder or file; ECUIO_ERR_INVALID_ARGUMENT once a session has
 * attached or on a second call; ECUIO_ERR_OUT_OF_MEMORY.
 */
ecuio_status_t ecuio_recorder_signal_file(ecuio_recorder_t* recorder,
                                          const ecuio_signal_file_t* file);
/*
 * Attaches recorder to session, before or after start (ADR-0056
 * 3), on the thread that starts and closes the session: copies the
 * session's defs (name, unit, kind, decimal places, plot rank), writes
 * events.log's header and sets the recording's zero, the moment of the
 * call. The recording holds the frames from then on; a started
 * session's header says what the link's state was ("link": "healthy"
 * for one that is OK with no episode) and which signals its focus held
 * ("focus", or "pick" for a default pick, when one is set: as many lines
 * as the names take, each under 4 KiB of them, which a reader appends).
 * A focus set or ended while the recorder takes frames is an activity
 * line of that kind word: "N signals: " and the names as the header
 * writes them (", at least M ms between sweeps" after the count when the
 * session asks requests and has a minimum), "more: " and the rest on
 * further lines of the same time, or "none: every signal asked"; a call
 * that changes none of the picks, the kind or the minimum writes no
 * line. Reply timing's counts in latency.csv are
 * the session's, cumulative since it started, so a recording begun
 * mid-session finds them already counted up. A session takes one
 * recorder at a time: once that one is closed, another can attach, and
 * a refused recorder is left as it was for a later try. An armed
 * recorder needs the session's set of conditions to hold an enabled
 * condition with record, or nothing could ever open a window.
 * ECUIO_ERR_NULL_ARGUMENT for a NULL session or recorder;
 * ECUIO_ERR_SESSION_CLOSED for a closed session;
 * ECUIO_ERR_INVALID_ARGUMENT for a recorder that has had a session, a
 * session that has a recorder, or an armed recorder with no condition
 * that records (the detail starts "no condition records");
 * ECUIO_ERR_OUT_OF_MEMORY when the defs' copy can't be made.
 */
ecuio_status_t ecuio_session_record(ecuio_session_t* session,
                                    ecuio_recorder_t* recorder);

/*
 * A note in events.log, stamped when called. Safe from any thread until
 * close; every caller's last call returns before ecuio_recorder_close.
 * ECUIO_OK once queued; ECUIO_ERR_INVALID_ARGUMENT before a session first
 * attaches; ECUIO_ERR_RECORDING_FAILED after a write failed;
 * ECUIO_ERR_NULL_ARGUMENT for a NULL recorder or line. A newline in the
 * line is written as a space; past 1 KB it is cut at a character
 * boundary. A full queue drops it and counts it.
 */
ecuio_status_t ecuio_recorder_note(ecuio_recorder_t* recorder,
                                   const char* utf8_line);

/* A marker in markers.csv; statuses as ecuio_recorder_note's */
ecuio_status_t ecuio_recorder_mark(ecuio_recorder_t* recorder,
                                   const char* utf8_label);

/* Safe from any thread until close */
ecuio_status_t ecuio_recorder_get_state(const ecuio_recorder_t* recorder,
                                        ecuio_recorder_state_t* out);

/* The folder, UTF-8 and absolute, copied terminated and cut to capacity;
 * *out_len is its full length, so a caller spots a cut by comparing. An
 * armed recorder's is its newest window's, given once its files and
 * header are written, and "" before the first. Safe from any thread
 * until close. */
ecuio_status_t ecuio_recorder_get_folder(const ecuio_recorder_t* recorder,
                                         char* utf8, uint32_t capacity,
                                         uint32_t* out_len);

/*
 * Detaches a session still attached, writes the summary (utf8_why first,
 * a line as a note's) and the files' last rows, closes them, stops the
 * writer and frees the handle, whatever it returns: ECUIO_OK when every
 * file ended whole, ECUIO_ERR_RECORDING_FAILED when a write had failed.
 * An armed recorder writes a window still open to its end and summary,
 * and one that never fired leaves nothing on disk but its root.
 * NULL is a safe no-op returning ECUIO_OK.
 */
ecuio_status_t ecuio_recorder_close(ecuio_recorder_t* recorder,
                                    const char* utf8_why);

/*
 * The reader (ADR-0049): a recording opened offline from its
 * folder. One pass at open reads events.log's header and signals.csv and
 * builds, per signal, its range and a summary for each second it has
 * samples in, beside each second's byte offset in the file; queries
 * answer from those and, zoomed in closer than a second a column, from
 * the raw rows of just the seconds they need. The same pass keeps
 * events.log's cond lines, a session's condition events (ADR-0063;
 * ecuio_recording_get_condition_event), and checks the copies
 * beside the recording against their hashes. Once open, every call but
 * close is safe from several threads at once on one handle.
 */

typedef struct ecuio_recording ecuio_recording_t; /* opaque */

/* "Nothing found": ecuio_recording_find and _text_at's *at_us, a
 * signal's first_us and last_us with no samples */
#define ECUIO_RECORDING_NONE UINT64_MAX

/* ecuio_recording_info_t.flags */
#define ECUIO_RECORDING_INFO_NO_SUMMARY 0x1u /* events.log has no end line:
                                                the process crashed or the
                                                power went; drops counted
                                                from its drop lines */
#define ECUIO_RECORDING_INFO_FRAMES                                            \
    0x2u /* the values were decoded from
                                                frames.csv at the open
                                                (ecuio_recording_open_frames),
                                                not read from signals.csv */
#define ECUIO_RECORDING_INFO_CONDITIONS_CUT                                    \
    0x4u /* events.log holds more cond lines than
            ECUIO_RECORDING_MAX_CONDITION_EVENTS: the first that many are
            kept, and condition_events counts them all */
#define ECUIO_RECORDING_INFO_CONVERSATION                                      \
    0x8u /* events.log's header has a conversation line: a plugin's code
            talked to the vehicle's modules in the session (ADR-0066),
            so its requests are among the frames */

/* The most cond lines the reader keeps (40 bytes each, so about 40 MiB,
 * beside a table of at most ECUIO_CONDITION_MAX_CONDITIONS keys): a
 * condition that flaps through a long recording */
#define ECUIO_RECORDING_MAX_CONDITION_EVENTS 1048576u

/* ecuio_recording_info_t.format: events.log's header */
#define ECUIO_RECORDING_FORMAT_UNKNOWN 0u /* none, or a first line the
                                             reader doesn't know */
#define ECUIO_RECORDING_FORMAT_OLDER   1u /* ADR-0017: kinds and decimal
                                             places inferred, no UTC */
#define ECUIO_RECORDING_FORMAT_CORE    2u /* ADR-0049's */
#define ECUIO_RECORDING_FORMAT_ENUMS   3u /* ADR-0049's with enum signals'
                                             labels (ADR-0051) */
#define ECUIO_RECORDING_FORMAT_KEYS    4u /* format 3 with each signal's
                                             values, labels and picks
                                             under its key (ADR-0065)
                                             */

typedef struct ecuio_recording_info {
    uint32_t flags;           /* ECUIO_RECORDING_INFO_* */
    uint32_t format;          /* ECUIO_RECORDING_FORMAT_* */
    uint32_t signal_count;
    uint32_t marker_count;
    uint64_t duration_us;     /* the latest host_us of a sample, a marker or
                                 an events.log line */
    uint64_t utc_start_us;    /* microseconds since 1970-01-01 UTC; 0 when
                                 the header has none */
    uint64_t rows_torn;       /* last rows dropped for having no newline */
    uint64_t records_dropped; /* the writer's, from the summary */
    uint64_t notes_dropped;
    uint64_t condition_events; /* events.log's cond lines that parse
                                  (ADR-0063; format 3 or
                                  later), every one counted;
                                  ecuio_recording_get_condition_event */
    uint64_t reserved[4];      /* zero; ABI growth space */
} ecuio_recording_info_t;

#if defined(__cplusplus)
static_assert(sizeof(ecuio_recording_info_t) == 96,
              "ecuio_recording_info_t size is ABI");
static_assert(offsetof(ecuio_recording_info_t, condition_events) == 56,
              "recording info condition_events offset is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(ecuio_recording_info_t) == 96,
               "ecuio_recording_info_t size is ABI");
_Static_assert(offsetof(ecuio_recording_info_t, condition_events) == 56,
               "recording info condition_events offset is ABI");
#endif

/* ecuio_recording_signal_t.flags */
#define ECUIO_RECORDING_SIGNAL_TEXT 0x1u /* a text kind: counts, no range */
/* A number shown as a word (format 3 or later): read as a number, its
 * labels from ecuio_recording_get_labels */
#define ECUIO_RECORDING_SIGNAL_ENUM 0x2u
#define ECUIO_RECORDING_SIGNAL_DESCRIBED 0x4u

typedef struct ecuio_recording_signal {
    char name[32];          /* as ecuio_signal_def_t holds them; in a
                               format 4 recording a signal no signal
                               line declares shows its key here */
    char unit[16];
    uint32_t flags;         /* ECUIO_RECORDING_SIGNAL_* */
    uint8_t decimal_places; /* an older recording's: the most its values
                               show, at most 3 */
    uint8_t plot_rank;      /* 0 in an older recording */
    uint8_t group;          /* ECUIO_SIGNAL_GROUP_* (ADR-0050); 0 in an
                               older recording */
    uint8_t reserved0[1];   /* zero */
    uint64_t samples;
    double lowest;          /* a number's; 0 for text or no samples */
    double highest;
    uint64_t first_us;      /* host_us; ECUIO_RECORDING_NONE with none */
    uint64_t last_us;
    char key[32];           /* what its values are kept under: its key
                               (ecuio_signal_key_t's text, ADR-0065)
                               in a format 4 recording and in
                               one opened through its frames; "" in an
                               older recording, whose signals go by
                               name. Zero from its NUL on. */
} ecuio_recording_signal_t;

#if defined(__cplusplus)
static_assert(sizeof(ecuio_recording_signal_t) == 128,
              "ecuio_recording_signal_t size is ABI");
static_assert(offsetof(ecuio_recording_signal_t, samples) == 56,
              "recording signal samples offset is ABI");
static_assert(offsetof(ecuio_recording_signal_t, group) == 54,
              "recording signal group offset is ABI");
static_assert(offsetof(ecuio_recording_signal_t, key) == 96,
              "recording signal key offset is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(ecuio_recording_signal_t) == 128,
               "ecuio_recording_signal_t size is ABI");
_Static_assert(offsetof(ecuio_recording_signal_t, samples) == 56,
               "recording signal samples offset is ABI");
_Static_assert(offsetof(ecuio_recording_signal_t, group) == 54,
               "recording signal group offset is ABI");
_Static_assert(offsetof(ecuio_recording_signal_t, key) == 96,
               "recording signal key offset is ABI");
#endif

/* A marker. Pointer last, as ecuio_value_t's: the label lives in the
 * reader and stays valid until ecuio_recording_close. */
typedef struct ecuio_recording_marker {
    uint64_t host_us;
    uint32_t flags;           /* zero */
    uint32_t label_length;    /* bytes, the terminator left out */
    uint64_t reserved[2];     /* zero; ABI growth space */
    const char* label_utf8;
} ecuio_recording_marker_t;

#if defined(__cplusplus)
static_assert(offsetof(ecuio_recording_marker_t, label_utf8) == 32,
              "recording marker label offset is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(offsetof(ecuio_recording_marker_t, label_utf8) == 32,
               "recording marker label offset is ABI");
#endif

/* One column of a range query: a number's lowest and highest in it, and
 * its sample count (a text signal's count alone; 0 with none) */
typedef struct ecuio_recording_column {
    double lowest;
    double highest;
    uint32_t samples;
    uint32_t flags; /* zero */
} ecuio_recording_column_t;

#if defined(__cplusplus)
static_assert(sizeof(ecuio_recording_column_t) == 24,
              "ecuio_recording_column_t size is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(ecuio_recording_column_t) == 24,
               "ecuio_recording_column_t size is ABI");
#endif

/* ecuio_recording_find_t.kind: an engine start is the engine speed
 * rising from a stop (ecuio_recording_find) */
#define ECUIO_RECORDING_FIND_THRESHOLD    1u
#define ECUIO_RECORDING_FIND_MARKER       2u
#define ECUIO_RECORDING_FIND_ENGINE_START 3u
/* An engine start's levels, in rpm: the engine-speed signal reaching
 * ECUIO_ENGINE_START_RPM after being below ECUIO_ENGINE_STOPPED_RPM. A
 * starter cranks an engine at 150-300 rpm, and an idle runs past 500. */
#define ECUIO_ENGINE_START_RPM   500
#define ECUIO_ENGINE_STOPPED_RPM 100
/* ecuio_recording_find_t.direction, for a threshold */
#define ECUIO_RECORDING_FIND_RISING  1u /* reaches level after being below
                                           level - hysteresis */
#define ECUIO_RECORDING_FIND_FALLING 2u /* reaches level after being above
                                           level + hysteresis */

/* What ecuio_recording_find looks for. Pointer last. */
typedef struct ecuio_recording_find {
    uint32_t kind;          /* ECUIO_RECORDING_FIND_* */
    uint32_t signal;        /* a threshold's signal index */
    uint32_t direction;     /* a threshold's ECUIO_RECORDING_FIND_RISING
                               or _FALLING */
    uint32_t flags;         /* zero */
    double level;
    double hysteresis;      /* 0 or more */
    uint64_t reserved[4];   /* zero; ABI growth space */
    const char* label_utf8; /* a marker's label, matched whole */
} ecuio_recording_find_t;

#if defined(__cplusplus)
static_assert(offsetof(ecuio_recording_find_t, label_utf8) == 64,
              "recording find label offset is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(offsetof(ecuio_recording_find_t, label_utf8) == 64,
               "recording find label offset is ABI");
#endif

/* One signal's statistics over a span (ecuio_recording_stats), as
 * signals.csv holds the values. first and last are the values in force
 * at t0_us and t1_us (the last sample at or before each); lowest, highest
 * and mean leave a NaN sample out. Each is NaN with none, and lowest_us
 * and highest_us (the first sample at each extreme) ECUIO_RECORDING_NONE. */
typedef struct ecuio_recording_stats {
    uint64_t samples; /* in the span, a NaN's included */
    double first;
    double last;
    double lowest;
    double highest;
    uint64_t lowest_us;
    uint64_t highest_us;
    double mean;          /* the samples' arithmetic mean */
    uint32_t flags;       /* zero */
    uint32_t reserved0;   /* zero */
    uint64_t reserved[3]; /* zero; ABI growth space */
} ecuio_recording_stats_t;

#if defined(__cplusplus)
static_assert(offsetof(ecuio_recording_stats_t, mean) == 56,
              "recording stats mean offset is ABI");
static_assert(sizeof(ecuio_recording_stats_t) == 96,
              "ecuio_recording_stats_t size is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(offsetof(ecuio_recording_stats_t, mean) == 56,
               "recording stats mean offset is ABI");
_Static_assert(sizeof(ecuio_recording_stats_t) == 96,
               "ecuio_recording_stats_t size is ABI");
#endif

/* ecuio_recording_step's direction; append-only */
#define ECUIO_RECORDING_STEP_FORWARD  1u
#define ECUIO_RECORDING_STEP_BACKWARD 2u

/* Called on the opening thread every few megabytes: of events.log first,
 * bytes_read then 0 and bytes_total the data file's, then of the data
 * file; a nonzero return cancels the open */
typedef int (*ecuio_open_progress_t)(uint64_t bytes_read,
                                     uint64_t bytes_total, void* user_data);

/* A long call's stop: asked whether to stop, a nonzero answer ends the
 * call with ECUIO_ERR_CANCELED. Called only on the thread that made the
 * call, before it returns; each call taking one says when it asks */
typedef int (*ecuio_cancel_t)(void* user_data);

/* ecuio_recording_signals_t.flags: NAMED, events.log's header names
 * signals.json and its SHA-256 (format 3 or later); PRESENT, signals.json is in
 * the folder; MATCH, named and present, and its SHA-256 the header's */
#define ECUIO_RECORDING_SIGNALS_NAMED   0x1u
#define ECUIO_RECORDING_SIGNALS_PRESENT 0x2u
#define ECUIO_RECORDING_SIGNALS_MATCH   0x4u

/* The signal file a recording was decoded with (ADR-0051):
 * copied into its folder as signals.json, its hash on events.log's
 * header, so a replay loading it decodes the same values */
typedef struct ecuio_recording_signals {
    uint32_t flags;       /* ECUIO_RECORDING_SIGNALS_* */
    uint32_t reserved0;   /* zero */
    uint64_t length;      /* signals.json's bytes; 0 when it's absent */
    char sha256[72];      /* the header's, 64 lowercase hex digits; ""
                              when it names none */
    uint64_t reserved[5]; /* zero; ABI growth space */
} ecuio_recording_signals_t;

#if defined(__cplusplus)
static_assert(sizeof(ecuio_recording_signals_t) == 128,
              "ecuio_recording_signals_t size is ABI");
static_assert(offsetof(ecuio_recording_signals_t, sha256) == 16,
              "recording signals sha256 offset is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(ecuio_recording_signals_t) == 128,
               "ecuio_recording_signals_t size is ABI");
_Static_assert(offsetof(ecuio_recording_signals_t, sha256) == 16,
               "recording signals sha256 offset is ABI");
#endif

/* ecuio_recording_conditions_t.flags, as the signal file's: NAMED,
 * events.log's header names conditions.json and its SHA-256 (format 3
 * or later);
 * PRESENT, conditions.json is in the folder; MATCH, named and present,
 * and its SHA-256 the header's */
#define ECUIO_RECORDING_CONDITIONS_NAMED   0x1u
#define ECUIO_RECORDING_CONDITIONS_PRESENT 0x2u
#define ECUIO_RECORDING_CONDITIONS_MATCH   0x4u

/* The set of conditions a recording's session judged (ADR-0063
 * 8): copied into its folder as conditions.json, its hash on events.log's
 * header, so ecuio_condition_set_load can load it again when MATCH */
typedef struct ecuio_recording_conditions {
    uint32_t flags;         /* ECUIO_RECORDING_CONDITIONS_* */
    uint32_t lines_skipped; /* cond lines that don't parse, passed by */
    uint64_t length;        /* conditions.json's bytes; 0 when it's absent */
    char sha256[72];        /* the header's, 64 lowercase hex digits; ""
                               when it names none */
    uint64_t events_lost;   /* condition events the recorder lost: the sum
                               of its drop lines that count them (format
                               3 or later), which stops at UINT64_MAX */
    uint64_t reserved[4];   /* zero; ABI growth space */
} ecuio_recording_conditions_t;

#if defined(__cplusplus)
static_assert(sizeof(ecuio_recording_conditions_t) == 128,
              "ecuio_recording_conditions_t size is ABI");
static_assert(offsetof(ecuio_recording_conditions_t, sha256) == 16,
              "recording conditions sha256 offset is ABI");
static_assert(offsetof(ecuio_recording_conditions_t, events_lost) == 88,
              "recording conditions events_lost offset is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(ecuio_recording_conditions_t) == 128,
               "ecuio_recording_conditions_t size is ABI");
_Static_assert(offsetof(ecuio_recording_conditions_t, sha256) == 16,
               "recording conditions sha256 offset is ABI");
_Static_assert(offsetof(ecuio_recording_conditions_t, events_lost) == 88,
               "recording conditions events_lost offset is ABI");
#endif

/* One cond line: an event of the recording's set, as the session gave it
 * (ecuio_condition_event_t), by its condition's key, since the reader
 * never loads conditions.json. No pointer, so every offset is the same
 * on every pointer width. */
typedef struct ecuio_recording_condition_event {
    uint64_t host_us;      /* the recording's time of the event */
    uint64_t timestamp_us; /* the session's, exact */
    double value;          /* the settling term's sample */
    uint32_t state;        /* ECUIO_CONDITION_OFF or _ON */
    uint32_t flags;        /* ECUIO_CONDITION_STALE, _FIRED, _HELD */
    uint32_t term;         /* the settling term's index */
    uint32_t reserved0;    /* zero */
    char key[32];          /* the condition's key, terminated */
    uint64_t reserved[2];  /* zero; ABI growth space */
} ecuio_recording_condition_event_t;

#if defined(__cplusplus)
static_assert(sizeof(ecuio_recording_condition_event_t) == 88,
              "ecuio_recording_condition_event_t size is ABI");
static_assert(offsetof(ecuio_recording_condition_event_t, key) == 40,
              "recording condition event key offset is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(ecuio_recording_condition_event_t) == 88,
               "ecuio_recording_condition_event_t size is ABI");
_Static_assert(offsetof(ecuio_recording_condition_event_t, key) == 40,
               "recording condition event key offset is ABI");
#endif

/*
 * Opens the recording in folder_utf8 (the folder holding its
 * signals.csv), reading it once. *out is NULL on every failure, which
 * leaves no file open and nothing allocated. ECUIO_OK;
 * ECUIO_ERR_NULL_ARGUMENT for a NULL folder or out; ECUIO_ERR_LOAD_FAILED
 * for a folder with no signals.csv or a file the reader refuses, with
 * ecuio_last_error_detail naming the file and line ("signals.csv line 12:
 * ..."), never the path; ECUIO_ERR_CANCELED when progress returned
 * nonzero; ECUIO_ERR_OUT_OF_MEMORY. A last row with no newline is
 * dropped and counted (rows_torn); a row earlier than the one before it
 * is refused. Rows added after the open aren't seen.
 */
ecuio_status_t ecuio_recording_open(const char* folder_utf8,
                                    ecuio_open_progress_t progress,
                                    void* user_data,
                                    ecuio_recording_t** out);

/*
 * Opens the recording in folder_utf8 with its values decoded from its
 * frames.csv through signal_set, as a session under that set decodes
 * them (ADR-0049): so a raw recording, or one
 * made before a signal file was written, has values. signals.csv isn't
 * read; events.log, markers.csv and signals.json are, as by
 * ecuio_recording_open, and every other reader call answers alike on the
 * handle, with ECUIO_RECORDING_INFO_FRAMES set. The reader keeps its own
 * copy of the set, which the caller may free once this returns. The
 * signals are the set's defs that decoded at least once, in the set's
 * order, each with its def's name, unit, decimal places, plot rank,
 * group and kind (TEXT and HEX are text, an ENUM has its labels); a
 * number reads as signals.csv would hold it, to 12 significant digits.
 * trap: 17 significant digits from 1e12 in either sign.
 * A frame on ISO 15765-4's IDs that isn't REASSEMBLED and carries a
 * Single, First or Consecutive Frame's PCI is a frame as it crossed the
 * bus: the message it completes decodes, at the time of its last frame;
 * a First Frame while a message on its ID is under way (two senders)
 * ends both. Memory beside ecuio_recording_open's: 16 bytes for each
 * second with frames, 24 for each computed signal's input in each such
 * second, and 256 each time a packed reply's lengths change.
 * ECUIO_OK; ECUIO_ERR_NULL_ARGUMENT for a NULL folder, set or out;
 * ECUIO_ERR_INVALID_ARGUMENT for a set ecuio_validate_signal_set refuses
 * (ECUIO_ERR_OUT_OF_MEMORY when it had no room to check the chains);
 * ECUIO_ERR_LOAD_FAILED for a folder with no frames.csv or a file the
 * reader refuses ("frames.csv line 12: ...", never the path);
 * ECUIO_ERR_CANCELED and ECUIO_ERR_OUT_OF_MEMORY as for
 * ecuio_recording_open, progress following frames.csv.
 */
ecuio_status_t ecuio_recording_open_frames(const char* folder_utf8,
                                           const ecuio_signal_set_t* signal_set,
                                           ecuio_open_progress_t progress,
                                           void* user_data,
                                           ecuio_recording_t** out);

/* ecuio_recording_open_frames with the signal file the set is of (NULL
 * for none), so each signal's key is the one a recording of that file
 * is written under: a computed signal's is its author's key, where the
 * set alone gives "id:<n>" (ecuio_signal_set_keys). The plain call is
 * this with a NULL file. ECUIO_ERR_INVALID_ARGUMENT too for a file of
 * another set. */
ecuio_status_t ecuio_recording_open_frames_with(
    const char* folder_utf8, const ecuio_signal_set_t* signal_set,
    const ecuio_signal_file_t* file, ecuio_open_progress_t progress,
    void* user_data, ecuio_recording_t** out);

/* The signal text names, by ecuio_signal_set_find's rule over the
 * recording's signals: the signal with that key, else the one signal
 * with that name (a recording older than format 4 has names alone).
 * *index is its place among the signals. ECUIO_ERR_NULL_ARGUMENT for a
 * NULL argument; ECUIO_ERR_INVALID_ARGUMENT, *index untouched and the
 * detail saying why, for text no signal has and for a name several
 * have, which lists their keys. */
ecuio_status_t ecuio_recording_find_signal(const ecuio_recording_t* r,
                                           const char* text_utf8,
                                           uint32_t* index);

/*
 * The getters. Every reader call returns ECUIO_ERR_NULL_ARGUMENT for a
 * NULL handle or out pointer and ECUIO_ERR_INVALID_ARGUMENT for a signal
 * or marker index past the count. Signals are in the header's order,
 * then any signals.csv names that the header lacks, in the order they
 * first appear; markers in time order.
 */
ecuio_status_t ecuio_recording_get_info(const ecuio_recording_t* r,
                                        ecuio_recording_info_t* out);
/* The signal file it was decoded with, as the open found it: signals.json
 * is hashed then, so MATCH says the bytes there now are the ones that
 * decoded it (a caller reads them from <folder>/signals.json, and a
 * caller that finds them changed since sees the hash differ). A
 * signals.json past ECUIO_SIGNAL_SET_MAX_BYTES, which
 * ecuio_signal_file_load_with refuses, is present but never MATCH. The
 * copy is the session's whole set: load it with
 * ECUIO_SIGNAL_FILE_LOAD_SET. */
ecuio_status_t ecuio_recording_get_signals(const ecuio_recording_t* r,
                                           ecuio_recording_signals_t* out);
/* The set of conditions it was judged by, as the open found it, and as
 * ecuio_recording_get_signals answers for the signal file. A conditions
 * line that isn't conditions.json and its SHA-256 names none; the open
 * goes on. A conditions.json past ECUIO_CONDITION_FILE_MAX_BYTES, which
 * ecuio_condition_set_load refuses, is present but never MATCH.
 * events_lost counts the events the recorder had no room for and never
 * wrote (its drop lines "the recording lost N condition events"): above
 * zero, a condition's cond lines may miss a firing or a turn OFF. */
ecuio_status_t
ecuio_recording_get_conditions(const ecuio_recording_t* r,
                               ecuio_recording_conditions_t* out);
/* The index-th cond line in events.log's order, which the recorder writes
 * in time order. A cond line is an activity line of format 3 or later
 * whose kind is cond; one that doesn't parse (a torn last line or one
 * past the longest row among them), or names a key past the
 * ECUIO_CONDITION_MAX_CONDITIONS a set holds, is left out and counted in
 * lines_skipped; an eighth field and after are passed by, and a flag
 * word the reader doesn't know is left out of flags. A line whose time
 * doesn't read is no activity line, of any kind. index runs below
 * info.condition_events and below ECUIO_RECORDING_MAX_CONDITION_EVENTS;
 * past it ECUIO_ERR_INVALID_ARGUMENT, out untouched. */
ecuio_status_t
ecuio_recording_get_condition_event(const ecuio_recording_t* r, uint64_t index,
                                    ecuio_recording_condition_event_t* out);
ecuio_status_t ecuio_recording_get_signal(const ecuio_recording_t* r,
                                          uint32_t index,
                                          ecuio_recording_signal_t* out);
ecuio_status_t ecuio_recording_get_marker(const ecuio_recording_t* r,
                                          uint32_t index,
                                          ecuio_recording_marker_t* out);

const char* ecuio_recording_signal_description(const ecuio_recording_t* r,
                                               uint32_t index);

/*
 * An enum signal's labels (ECUIO_RECORDING_SIGNAL_ENUM), raw values
 * ascending, as ecuio_signal_set_t's enums hold them: *count gets them
 * all and the first capacity are copied to entries (capacity 0 with
 * entries NULL for the count). Any other signal has none, count 0.
 * ECUIO_ERR_NULL_ARGUMENT for NULL entries with a capacity.
 */
ecuio_status_t ecuio_recording_get_labels(const ecuio_recording_t* r,
                                          uint32_t signal,
                                          ecuio_enum_entry_t* entries,
                                          uint32_t capacity,
                                          uint32_t* count);

/*
 * An enum signal's label for a raw value, as ecuio_enum_label gives one:
 * NULL for a raw value with no label, a signal that isn't an enum or
 * past the count, or a NULL handle (a UI shows the number). Valid until
 * ecuio_recording_close.
 */
const char* ecuio_recording_enum_label(const ecuio_recording_t* r,
                                       uint32_t signal, uint32_t raw);

/*
 * Fills column_count columns over [t0_us, t1_us) for each of the
 * signal_count signal indexes in signal_ids (a name Qt's "signals"
 * macro can't take): columns holds signal_count x column_count entries,
 * signal by signal. Columns of a second or more combine the
 * per-second summaries, each second in the column it starts in (the
 * first, for one that starts before t0_us); narrower ones read the raw
 * rows of the seconds they cover. ECUIO_ERR_INVALID_ARGUMENT also for
 * t0_us >= t1_us or a count of 0; ECUIO_ERR_RECORDING_CHANGED when a
 * row read again no longer parses, or the file went away.
 */
ecuio_status_t ecuio_recording_query(const ecuio_recording_t* r,
                                     const uint32_t* signal_ids,
                                     uint32_t signal_count, uint64_t t0_us,
                                     uint64_t t1_us,
                                     ecuio_recording_column_t* columns,
                                     uint32_t column_count);

/*
 * The value in force at t_us, as signals.csv holds it (the last sample
 * at or before t_us), copied terminated and cut to capacity (at least
 * 1), and its time. Before the signal's first sample: an empty string and
 * *at_us ECUIO_RECORDING_NONE, with ECUIO_OK. ECUIO_ERR_RECORDING_CHANGED
 * as for a query.
 */
ecuio_status_t ecuio_recording_text_at(const ecuio_recording_t* r,
                                       uint32_t signal, uint64_t t_us,
                                       char* utf8, uint32_t capacity,
                                       uint64_t* at_us);

/*
 * The first time at or after from_us that what describes: a threshold's
 * sample reaching its level, counting only samples from from_us on, a
 * marker with the label, or an engine start. An engine start is the
 * engine-speed signal's rising threshold at ECUIO_ENGINE_START_RPM with
 * a hysteresis of ECUIO_ENGINE_START_RPM - ECUIO_ENGINE_STOPPED_RPM: a
 * sample below ECUIO_ENGINE_STOPPED_RPM arms it, so a recording that
 * starts with the engine running finds nothing until a later start. The
 * engine-speed signal is the number signal whose unit is "rpm", ASCII
 * case ignored (obd2's and the mock's say "RPM"): of several, the one of
 * the lowest nonzero plot_rank, else the first in the recording's order;
 * with none, nothing is found. Its signal, direction, level and
 * hysteresis are 0. Nothing found is ECUIO_OK with *at_us
 * ECUIO_RECORDING_NONE. ECUIO_ERR_INVALID_ARGUMENT also for an unknown
 * kind or direction, a negative or NaN hysteresis, nonzero flags or
 * reserved, a threshold on a text signal, or an engine start with a
 * nonzero signal, direction, level or hysteresis;
 * ECUIO_ERR_NULL_ARGUMENT for a marker's NULL label.
 */
ecuio_status_t ecuio_recording_find(const ecuio_recording_t* r,
                                    const ecuio_recording_find_t* what,
                                    uint64_t from_us, uint64_t* at_us);

/*
 * ecuio_recording_find with a way to stop it (ecuio_cancel_t): cancel,
 * when not NULL, is asked once the arguments pass and before each
 * second's rows are read. A nonzero answer ends the call with
 * ECUIO_ERR_CANCELED ("the search was canceled" in the detail) and
 * *at_us ECUIO_RECORDING_NONE. A NULL cancel is ecuio_recording_find.
 * cancel runs on the calling thread, so what it reads to decide (a flag
 * another thread sets) is the caller's to make safe across threads; it
 * may call the reader's queries, never close.
 */
ecuio_status_t ecuio_recording_find_with(const ecuio_recording_t* r,
                                         const ecuio_recording_find_t* what,
                                         uint64_t from_us,
                                         ecuio_cancel_t cancel, void* user_data,
                                         uint64_t* at_us);

/*
 * Fills out[i] with the statistics of signal_ids[i] over the closed span
 * [t0_us, t1_us]: a sample exactly at t1_us counts, where
 * ecuio_recording_query's half-open [t0_us, t1_us) leaves it out. The
 * span's whole seconds come from the per-second summaries, its partial
 * seconds and any second holding a NaN from their raw rows. The mean
 * takes the samples that aren't NaN: an inf makes it inf, and an inf and
 * a -inf in one span make it NaN. A text signal's entry has samples
 * alone, its numbers NaN and its times ECUIO_RECORDING_NONE.
 * ECUIO_ERR_INVALID_ARGUMENT for t0_us >= t1_us, a count of 0 or an index
 * past the signals; ECUIO_ERR_RECORDING_CHANGED as for a query.
 */
ecuio_status_t ecuio_recording_stats(const ecuio_recording_t* r,
                                     const uint32_t* signal_ids,
                                     uint32_t signal_count, uint64_t t0_us,
                                     uint64_t t1_us,
                                     ecuio_recording_stats_t* out);

/*
 * The signal's first sample strictly after t_us
 * (ECUIO_RECORDING_STEP_FORWARD) or strictly before it (_BACKWARD), for a
 * cursor stepping a sample at a time: *at_us, or ECUIO_RECORDING_NONE
 * past the last sample or before the first, with ECUIO_OK.
 * ECUIO_ERR_INVALID_ARGUMENT for an unknown direction or an index past
 * the signals; ECUIO_ERR_RECORDING_CHANGED as for a query.
 */
ecuio_status_t ecuio_recording_step(const ecuio_recording_t* r, uint32_t signal,
                                    uint64_t t_us, uint32_t direction,
                                    uint64_t* at_us);

/* --- The navigation aids (ADR-0056) --- */

/* ecuio_recording_role_signal's role; append-only */
#define ECUIO_RECORDING_ROLE_ENGINE_SPEED  1u
#define ECUIO_RECORDING_ROLE_VEHICLE_SPEED 2u
#define ECUIO_RECORDING_ROLE_THROTTLE      3u
#define ECUIO_RECORDING_ROLE_ENGINE_LOAD   4u

/*
 * The number signal core picks for role, by its unit and name (ASCII case
 * ignored): engine speed, the unit "rpm" (ecuio_recording_find's engine
 * speed); vehicle speed, "km/h" or "mph" with "speed" in the name;
 * throttle, "%" with "throttle" or "pedal" in the name and neither
 * "relative" nor "commanded"; engine load, "%" with "load". Of several,
 * the one of the lowest nonzero plot_rank, else the first in the
 * recording's order. *index, or UINT32_MAX with none, with ECUIO_OK.
 * ECUIO_ERR_INVALID_ARGUMENT for an unknown role.
 */
ecuio_status_t ecuio_recording_role_signal(const ecuio_recording_t* r,
                                           uint32_t role, uint32_t* index);

/* ecuio_stretch_rules_t.kinds */
#define ECUIO_STRETCH_PULLS   0x1u
#define ECUIO_STRETCH_CRUISES 0x2u

/* ecuio_stretch_rules_t.flags: where a pull ends. Clear, it ends at the
 * lift: the run's last sample at the level (throttle, or engine load with
 * no throttle signal), so a pull run onto the limiter includes the fuel
 * cut; set, at vehicle speed's first sample at its highest in the run,
 * which leaves the fuel cut out. No effect with no vehicle-speed signal,
 * where the lift ends it either way. */
#define ECUIO_STRETCH_PULL_ENDS_AT_TOP_SPEED 0x1u

/* The defaults a zero field of ecuio_stretch_rules_t takes, from road
 * logs sampled at 3 to 4 Hz (ADR-0056). The gap
 * outlasts the lift between two gears, 925 ms at the longest, and stays
 * under the 2.2 s the closest two pulls there stood apart. The rise sits
 * between the largest climb a false pull made (540 rpm, a launch held on
 * the two-step; 180 rpm, a stab at the throttle) and the smallest a real
 * pull made (1000 rpm); the gain between the stab's 8 km/h and the
 * 14 km/h a pull in top gear gained. The cruise's floor is 35 mph
 * exactly (1 mph = 1.609344 km/h). */
#define ECUIO_STRETCH_DEFAULT_PULL_LEVEL           80.0
#define ECUIO_STRETCH_DEFAULT_PULL_LOAD_LEVEL      80.0
#define ECUIO_STRETCH_DEFAULT_PULL_HOLD_US         1000000u
#define ECUIO_STRETCH_DEFAULT_PULL_GAP_US          1500000u
#define ECUIO_STRETCH_DEFAULT_PULL_RISE            750.0
#define ECUIO_STRETCH_DEFAULT_PULL_GAIN            10.0
#define ECUIO_STRETCH_DEFAULT_CRUISE_HOLD_US       10000000u
#define ECUIO_STRETCH_DEFAULT_CRUISE_SPEED_BAND    2.0
#define ECUIO_STRETCH_DEFAULT_CRUISE_THROTTLE_BAND 3.0
#define ECUIO_STRETCH_DEFAULT_CRUISE_FLOOR         56.32704

/* What ecuio_recording_stretches looks for. A zero level, time, band,
 * rise or gain takes its default; a role index of UINT32_MAX takes core's
 * pick (ecuio_recording_role_signal). Speeds are in km/h; a speed signal
 * in mph has them converted. */
typedef struct ecuio_stretch_rules {
    uint32_t kinds;              /* ECUIO_STRETCH_*: which to find, one or
                                    both */
    uint32_t flags;              /* ECUIO_STRETCH_PULL_ENDS_AT_TOP_SPEED or
                                    zero */
    double pull_level;           /* throttle, % */
    double pull_load_level;      /* engine load, %, with no throttle */
    uint64_t pull_hold_us;       /* the shortest pull */
    uint64_t pull_gap_us;        /* a dip under the level shorter than
                                    this stays inside the pull */
    uint64_t cruise_hold_us;     /* the shortest cruise */
    double cruise_speed_band;    /* km/h */
    double cruise_throttle_band; /* % */
    double cruise_floor;         /* km/h */
    uint32_t throttle;           /* signal indexes, or UINT32_MAX */
    uint32_t engine_load;
    uint32_t vehicle_speed;
    uint32_t engine_speed;
    double pull_min_rise; /* engine speed's least climb in a pull, rpm */
    double pull_min_gain; /* km/h a pull gains at least, with no engine
                             speed */
    uint64_t reserved[2]; /* zero; ABI growth space */
} ecuio_stretch_rules_t;

#if defined(__cplusplus)
static_assert(offsetof(ecuio_stretch_rules_t, throttle) == 72,
              "stretch rules throttle offset is ABI");
static_assert(offsetof(ecuio_stretch_rules_t, pull_min_rise) == 88,
              "stretch rules pull_min_rise offset is ABI");
static_assert(sizeof(ecuio_stretch_rules_t) == 120,
              "ecuio_stretch_rules_t size is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(offsetof(ecuio_stretch_rules_t, throttle) == 72,
               "stretch rules throttle offset is ABI");
_Static_assert(offsetof(ecuio_stretch_rules_t, pull_min_rise) == 88,
               "stretch rules pull_min_rise offset is ABI");
_Static_assert(sizeof(ecuio_stretch_rules_t) == 120,
               "ecuio_stretch_rules_t size is ABI");
#endif

/* ecuio_recording_stretch_t.kind; append-only */
#define ECUIO_RECORDING_STRETCH_PULL   1u
#define ECUIO_RECORDING_STRETCH_CRUISE 2u

/* ecuio_recording_stretch_t.flags: BY_LOAD, a pull found by engine load;
 * BY_ENGINE_SPEED, a pull measured by engine speed, with no vehicle
 * speed; NO_THROTTLE, a cruise found by speed alone; CUT_START and
 * CUT_END, a stretch that reached past the range's start or its end */
#define ECUIO_RECORDING_STRETCH_BY_LOAD         0x1u
#define ECUIO_RECORDING_STRETCH_BY_ENGINE_SPEED 0x2u
#define ECUIO_RECORDING_STRETCH_NO_THROTTLE     0x4u
#define ECUIO_RECORDING_STRETCH_CUT_START       0x8u
#define ECUIO_RECORDING_STRETCH_CUT_END         0x10u

/* A stretch found. signal is the one measured: a pull's vehicle speed
 * (or engine speed), a cruise's vehicle speed, in that signal's unit. */
typedef struct ecuio_recording_stretch {
    uint32_t kind;   /* ECUIO_RECORDING_STRETCH_* */
    uint32_t signal; /* its index */
    uint64_t from_us;
    uint64_t to_us;
    double start;         /* a pull: the value in force at from_us; a
                             cruise: its speed samples' mean */
    double end;           /* a pull: at to_us; a cruise: the mean again */
    uint32_t flags;       /* ECUIO_RECORDING_STRETCH_BY_LOAD and the rest */
    uint32_t reserved0;   /* zero */
    uint64_t reserved[2]; /* zero; ABI growth space */
} ecuio_recording_stretch_t;

#if defined(__cplusplus)
static_assert(offsetof(ecuio_recording_stretch_t, flags) == 40,
              "recording stretch flags offset is ABI");
static_assert(sizeof(ecuio_recording_stretch_t) == 64,
              "ecuio_recording_stretch_t size is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(offsetof(ecuio_recording_stretch_t, flags) == 40,
               "recording stretch flags offset is ABI");
_Static_assert(sizeof(ecuio_recording_stretch_t) == 64,
               "ecuio_recording_stretch_t size is ABI");
#endif

/*
 * The stretches of rules->kinds within [from_us, to_us], in time order:
 * *count gets them all and the first capacity are copied to out
 * (capacity 0 with out NULL for the count). One pass over the role
 * signals' raw rows in the range and a sample on each side of it.
 *
 * A pull: a run of throttle samples at or above pull_level (engine load
 * at pull_load_level with no throttle signal, BY_LOAD) lasting
 * pull_hold_us, a dip under the level shorter than pull_gap_us, from the
 * dip's first sample to the next at the level, kept inside it; it ends at
 * the run's last sample at the level, the lift, or with
 * ECUIO_STRETCH_PULL_ENDS_AT_TOP_SPEED at vehicle speed's first sample at
 * its highest in the run, so the limiter's flat speed ends it; with a
 * vehicle-speed signal speed must have risen over it either way. With
 * no speed signal the whole run is the pull (BY_ENGINE_SPEED), since an
 * upshift drops engine speed. Engine speed must climb pull_min_rise
 * inside the pull: the most a sample stands above an earlier one, the
 * value in force at the pull's start counted, so a pull through an
 * upshift that ends under where it began still counts, and a stab at
 * the throttle or a launch held at a standstill doesn't. With no
 * engine-speed signal vehicle speed must gain pull_min_gain instead. No
 * throttle or load signal, or neither speed, finds no pull.
 *
 * A cruise: a run from a vehicle-speed sample at or above cruise_floor,
 * lasting cruise_hold_us, in which speed stays within cruise_speed_band
 * and throttle (when there is one; else NO_THROTTLE) within
 * cruise_throttle_band. It ends at the first sample that would put a
 * band past its width or speed under the floor, and the next may start
 * at that speed sample. No speed signal finds no cruise.
 *
 * A stretch reaching past the range is cut at its edge (CUT_START,
 * CUT_END), measured again over what is left, and left out when that is
 * shorter than its hold or a pull no longer rises as its rule asks.
 *
 * ECUIO_ERR_NULL_ARGUMENT for NULL rules or count, or NULL out with a
 * capacity; ECUIO_ERR_INVALID_ARGUMENT for kinds of 0 or one this core
 * doesn't know, a flag this core doesn't know or nonzero reserved, a
 * negative or NaN level, band, rise or gain, a role index past the signals
 * or on a text signal, or from_us >= to_us; ECUIO_ERR_RECORDING_CHANGED as for a query.
 */
ecuio_status_t ecuio_recording_stretches(const ecuio_recording_t* r,
                                         const ecuio_stretch_rules_t* rules,
                                         uint64_t from_us, uint64_t to_us,
                                         ecuio_recording_stretch_t* out,
                                         uint32_t capacity, uint32_t* count);

/*
 * ecuio_recording_stretches with a way to stop it (ecuio_cancel_t):
 * cancel, when not NULL, is asked once the arguments pass and before
 * each second's rows are read. A nonzero answer ends the call with
 * ECUIO_ERR_CANCELED ("the search was canceled" in the detail) and
 * *count 0, out unwritten. A NULL cancel is ecuio_recording_stretches.
 * cancel's rules are ecuio_recording_find_with's.
 */
ecuio_status_t ecuio_recording_stretches_with(
    const ecuio_recording_t* r, const ecuio_stretch_rules_t* rules,
    uint64_t from_us, uint64_t to_us, ecuio_cancel_t cancel, void* user_data,
    ecuio_recording_stretch_t* out, uint32_t capacity, uint32_t* count);

/* Frees the reader. NULL is a safe no-op. No other call on the handle
 * may overlap it. */
void ecuio_recording_close(ecuio_recording_t* r);

/* --- The frames check (ADR-0049) ---------------------------- */

/* The defaults a zero field of ecuio_check_options_t takes */
#define ECUIO_CHECK_DEFAULT_GAP_US         1000000u /* 1 s */
#define ECUIO_CHECK_DEFAULT_RATE_DROP_X100 1000u    /* 10x the median */
#define ECUIO_CHECK_DEFAULT_SETTLE_US      2000000u /* 2 s */

/* What the check looks for; zero fields take the defaults */
typedef struct ecuio_check_options {
    uint64_t gap_us;         /* 0 for the default; a recording that names
                                a focus's minimum time between sweeps
                                (ADR-0056) has it added here,
                                since a sweep can end in that long a wait */
    uint32_t rate_drop_x100; /* 0 for the default; else more than 100 */
    uint32_t flags;          /* zero */
    uint64_t settle_us;      /* 0 for the default */
    uint64_t reserved[4];    /* zero; ABI growth space */
} ecuio_check_options_t;

#if defined(__cplusplus)
static_assert(sizeof(ecuio_check_options_t) == 56,
              "ecuio_check_options_t size is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(ecuio_check_options_t) == 56,
               "ecuio_check_options_t size is ABI");
#endif

/* ecuio_check_finding_t.kind; append-only, and the summary's counts index */
#define ECUIO_CHECK_GAP       1u /* no frame at all for longer than gap_us,
                                    outside a sleep: the whole bus's */
#define ECUIO_CHECK_RATE_DROP 2u /* an ID's intervals past rate_drop_x100 /
                                    100 of its median; a run of them one */
#define ECUIO_CHECK_LATE_ID   3u /* an ID first seen more than settle_us
                                    after the first frame */
#define ECUIO_CHECK_OVERFLOW  4u /* frames flagged OVERFLOW, a run of them
                                    one: the whole bus's */
#define ECUIO_CHECK_ISOTP     5u /* on ISO 15765-4's IDs, a consecutive frame
                                    out of order, or a first frame never
                                    completed */
#define ECUIO_CHECK_LINK      6u /* an events.log link line: code its state,
                                    count its episodes */
#define ECUIO_CHECK_ASLEEP    7u /* an events.log asleep line: the sleep */

/* ecuio_check_finding_t.flags */
#define ECUIO_CHECK_FINDING_WHOLE_BUS 0x1u /* no ID's: a gap, an overflow,
                                              a link line, a sleep */
#define ECUIO_CHECK_FINDING_EXTENDED  0x2u /* a 29-bit ID */
#define ECUIO_CHECK_FINDING_OPEN      0x4u

/* One finding. Passed to the callback as the check settles it, in the
 * order it reads: at the frame or events.log line that ends it, so a run
 * comes after what began within it; at_us and length_us place it. */
typedef struct ecuio_check_finding {
    uint32_t kind;           /* ECUIO_CHECK_* */
    uint32_t arbitration_id; /* the ID's; 0 with WHOLE_BUS (0x000 is an ID) */
    uint64_t at_us;          /* host_us where it starts */
    uint64_t length_us;      /* how long it lasted; 0 for an instant */
    uint64_t count;          /* the frames it covers; a link's episodes */
    uint32_t flags;          /* ECUIO_CHECK_FINDING_* */
    int32_t code;            /* a link's state (an ecuio_status_t); else 0 */
    uint64_t reserved[2];    /* zero; ABI growth space */
} ecuio_check_finding_t;

#if defined(__cplusplus)
static_assert(sizeof(ecuio_check_finding_t) == 56,
              "ecuio_check_finding_t size is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(ecuio_check_finding_t) == 56,
               "ecuio_check_finding_t size is ABI");
#endif

/* ecuio_check_summary_t.flags: why ISO-TP sequences weren't checked */
#define ECUIO_CHECK_SKIPPED_ISOTP       0x1u /* the kind was skipped */
#define ECUIO_CHECK_ISOTP_FLAGS_UNKNOWN 0x2u /* events.log doesn't say its
                                                frame flags are complete (an
                                                older recording, a replay of
                                                one, or no events.log) */
#define ECUIO_CHECK_ISOTP_NO_WIRE       0x4u /* no frame on ISO 15765-4's IDs
                                                came as it crossed the bus:
                                                each a reassembled payload,
                                                or none */
#define ECUIO_CHECK_IDS_FULL 0x8u

typedef struct ecuio_check_summary {
    uint64_t duration_us;  /* the latest host_us of a frame or an
                              events.log line */
    uint64_t frames;
    uint32_t ids;          /* IDs seen, error frames left out */
    uint32_t flags;        /* ECUIO_CHECK_SKIPPED_ISOTP and why */
    uint64_t counts[8];    /* findings by kind: counts[ECUIO_CHECK_GAP] and
                              on; a kind past the eighth only through the
                              callback */
    uint64_t torn_rows;    /* frames.csv's last row dropped (section 7) */
    uint64_t reserved[4];  /* zero; ABI growth space */
} ecuio_check_summary_t;

#if defined(__cplusplus)
static_assert(sizeof(ecuio_check_summary_t) == 128,
              "ecuio_check_summary_t size is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(ecuio_check_summary_t) == 128,
               "ecuio_check_summary_t size is ABI");
#endif

/* Called on the checking thread, once per finding; a nonzero return stops
 * the check (ECUIO_ERR_CANCELED) */
typedef int (*ecuio_check_finding_callback_t)(
    const ecuio_check_finding_t* finding, void* user_data);

/*
 * One pass over the recording in folder_utf8: frames.csv, and events.log's
 * header, link and asleep lines when it has one. Memory follows the IDs
 * seen, not the file. options NULL for every default; finding NULL for the
 * summary alone; progress as ecuio_recording_open's, over frames.csv.
 * *out is filled on success and on a stop. ECUIO_OK; ECUIO_ERR_NULL_ARGUMENT
 * for a NULL folder or out; ECUIO_ERR_INVALID_ARGUMENT for nonzero flags or
 * reserved, or a rate_drop_x100 of 1 to 100; ECUIO_ERR_LOAD_FAILED for a
 * folder with no frames.csv or a row the check refuses ("frames.csv line
 * N: ...", never the path; a row earlier than the one before it among
 * them); ECUIO_ERR_CANCELED when progress or finding returned nonzero;
 * ECUIO_ERR_OUT_OF_MEMORY. A last row with no newline is dropped and
 * counted (torn_rows).
 */
ecuio_status_t ecuio_recording_check(const char* folder_utf8,
                                     const ecuio_check_options_t* options,
                                     ecuio_open_progress_t progress,
                                     ecuio_check_finding_callback_t finding,
                                     void* user_data,
                                     ecuio_check_summary_t* out);

/* --- Exports and imports (ADR-0054) --------------------------------- */

/* ecuio_export_options_t.format; append-only */
#define ECUIO_EXPORT_FOLDER 1u /* a scrubbed copy of the folder */
#define ECUIO_EXPORT_CSV    2u /* the values over a range, a row each */
#define ECUIO_EXPORT_PCAPNG 3u /* the frames for Wireshark (section 3) */
#define ECUIO_EXPORT_ASC    4u

/* ecuio_export_options_t.flags */
#define ECUIO_EXPORT_RAW 0x1u /* the recording as it is, not scrubbed: an
                                 explicit choice, never the default */

/* What a scrubbed export leaves out, by class (section 1): the indexes of
 * ecuio_export_report_t.left_out. A failed check's class is its index
 * plus one (ecuio_export_report_t.failed_class, 0 for none). */
#define ECUIO_EXPORT_LEFT_OUT_IDENTIFICATION 0u /* identification replies'
                                                   frames, every segment of
                                                   a segmented one: Service
                                                   09, 62 F180-F1FF */
#define ECUIO_EXPORT_LEFT_OUT_UNATTRIBUTABLE 1u
#define ECUIO_EXPORT_LEFT_OUT_TEXT_VALUES    2u /* text signals' values */
#define ECUIO_EXPORT_LEFT_OUT_ACTIVITY       3u /* activity lines of a kind
                                                   the export doesn't know */
#define ECUIO_EXPORT_LEFT_OUT_VIN_SHAPED     4u /* the frames of messages
                                                   holding 17 VIN characters
                                                   inside a longer run, by
                                                   their check digit; one of
                                                   exactly 17 fails the
                                                   export */
#define ECUIO_EXPORT_LEFT_OUT_VIN_MASKED     5u /* the VIN-shaped tokens of
                                                   text a user wrote (names,
                                                   labels, markers) a CSV or
                                                   a folder copy writes as
                                                   '*', one each; never a
                                                   failed check's class */
#define ECUIO_EXPORT_LEFT_OUT_ACCESS         6u
#define ECUIO_EXPORT_LEFT_OUT_COUNT          7u

#define ECUIO_EXPORT_REPORT_ACCESS_UNCUT 0x1u

/* ecuio_export_options_t.layout, the CSV's (ADR-0056) */
#define ECUIO_CSV_WIDE 0u /* a column a signal, a row a sweep or a grid */
#define ECUIO_CSV_LONG 1u /* a row a value: time_s,signal,unit,value */

typedef struct ecuio_export_options {
    uint32_t format;           /* ECUIO_EXPORT_* */
    uint32_t flags;            /* ECUIO_EXPORT_RAW, or 0 */
    uint64_t from_us;          /* host_us, from_us to to_us inclusive;
                                  to_us 0 is the end, so 0 and 0 is all
                                  of it */
    uint64_t to_us;
    const char* folder_utf8;   /* the recording's folder */
    const char* out_path_utf8; /* the file to write, refused when it
                                  exists: written under a name of its
                                  own beside it, renamed into place
                                  once checked */
    /* The CSV's shape (ADR-0056); 0 or NULL throughout for
     * the other formats and for ECUIO_CSV_LONG */
    uint32_t layout;                 /* ECUIO_CSV_WIDE (0, the default) or
                                  ECUIO_CSV_LONG */
    uint32_t row_ms;                 /* wide: 0 a row a sweep, else a grid this
                                  many ms apart from the recording's zero */
    uint32_t units;                  /* wide: ECUIO_UNITS_* (signals.h) */
    uint32_t column_count;           /* wide: the columns named below; 0 takes
                                  the header's focus line, else every
                                  number signal in the recording's order */
    const char* const* columns_utf8; /* the columns in order, each by its
                                  key or its name */
    uint64_t reserved[1];            /* zero; ABI growth space */
} ecuio_export_options_t;

#if defined(__cplusplus)
static_assert(offsetof(ecuio_export_options_t, layout) ==
                  24 + 2 * sizeof(void*),
              "export options layout offset is ABI");
static_assert(offsetof(ecuio_export_options_t, columns_utf8) ==
                  40 + 2 * sizeof(void*),
              "export options columns offset is ABI");
static_assert(sizeof(ecuio_export_options_t) == 56 + 2 * sizeof(void*),
              "ecuio_export_options_t size is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(offsetof(ecuio_export_options_t, layout) ==
                   24 + 2 * sizeof(void*),
               "export options layout offset is ABI");
_Static_assert(offsetof(ecuio_export_options_t, columns_utf8) ==
                   40 + 2 * sizeof(void*),
               "export options columns offset is ABI");
_Static_assert(sizeof(ecuio_export_options_t) == 56 + 2 * sizeof(void*),
               "ecuio_export_options_t size is ABI");
#endif

typedef struct ecuio_export_report {
    uint64_t frames;   /* written, made-up ones among them; 0 for CSV */
    uint64_t made_up;  /* re-segmented from a reassembled message, each
                          marked so (section 3) */
    uint64_t left_out[8];  /* by ECUIO_EXPORT_LEFT_OUT_*, the frames
                              (pcapng) or values (CSV) each class left
                              out */
    uint32_t failed_class; /* the check's: a class plus one, 0 when it
                              passed or didn't run */
    uint32_t flags;
    uint64_t values;      /* CSV, folder: the values written; 0 for pcapng */
    uint64_t signal_count; /* CSV, folder: the signals they're of */
    uint32_t files;          /* folder: the files written */
    uint32_t files_left_out; /* folder: the files it doesn't know */
    uint64_t rows;           /* CSV wide: the rows written (values counts
                                the filled cells, signal_count the
                                columns); 0 otherwise */
} ecuio_export_report_t;

#if defined(__cplusplus)
static_assert(ECUIO_EXPORT_LEFT_OUT_COUNT <= 8,
              "the report holds 8 classes");
static_assert(sizeof(ecuio_export_report_t) == 120,
              "ecuio_export_report_t size is ABI");
static_assert(offsetof(ecuio_export_report_t, failed_class) == 80,
              "export report failed_class offset is ABI");
static_assert(offsetof(ecuio_export_report_t, values) == 88,
              "export report values offset is ABI");
static_assert(offsetof(ecuio_export_report_t, files) == 104,
              "export report files offset is ABI");
static_assert(offsetof(ecuio_export_report_t, files_left_out) == 108,
              "export report files_left_out offset is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(ECUIO_EXPORT_LEFT_OUT_COUNT <= 8, "the report holds 8 classes");
_Static_assert(sizeof(ecuio_export_report_t) == 120,
               "ecuio_export_report_t size is ABI");
_Static_assert(offsetof(ecuio_export_report_t, failed_class) == 80,
               "export report failed_class offset is ABI");
_Static_assert(offsetof(ecuio_export_report_t, values) == 88,
               "export report values offset is ABI");
_Static_assert(offsetof(ecuio_export_report_t, files) == 104,
               "export report files offset is ABI");
_Static_assert(offsetof(ecuio_export_report_t, files_left_out) == 108,
               "export report files_left_out offset is ABI");
#endif

/*
 * Writes the recording in options->folder_utf8 to options->out_path_utf8
 * in options->format, its frames between from_us and to_us, scrubbed by
 * construction unless ECUIO_EXPORT_RAW (ADR-0054): each
 * class's frames or values left out and counted in *report, then the
 * written bytes, and every message as it was before any segmenting,
 * searched for the recording's own identity values and VIN-shaped
 * tokens; one match fails the export, leaving no file, with the class
 * in report->failed_class. Two kinds of match are left out instead: a
 * message holding a VIN inside a longer run of letters and digits (its
 * frames, ECUIO_EXPORT_LEFT_OUT_VIN_SHAPED), and a VIN-shaped token in
 * text a user wrote (a signal's name or unit, a marker's label, the
 * signal and condition files), written as '*' and counted in
 * ECUIO_EXPORT_LEFT_OUT_VIN_MASKED; a folder copy that masks anything
 * holds masks.txt, which says so. The recording's own identity values
 * fail it wherever they stand. ECUIO_EXPORT_CSV writes signals.csv's number
 * values. ECUIO_CSV_WIDE, the default (ADR-0056): a
 * column a signal, Time (ms) first; a row each time every column in
 * the rule has a sample newer than the last row, at the completing
 * sample's time in whole ms from the recording's zero, each cell the
 * column's newest value, held, never interpolated; a column with no
 * sample for 1 s, or 3x its usual interval when that is longer, leaves
 * the rule and its cells stay empty until its next sample; with
 * row_ms, a grid of that many ms from the zero instead, each row the
 * newest values at its time, a row with no new cell skipped. The
 * columns are columns_utf8's signals in order, each named by its key
 * or by a name one signal has (ecuio_recording_find_signal's rule
 * over the header's signals; a text no signal has is an empty column,
 * headed as given), else the header's focus line's, else every
 * number signal in the recording's order that has a sample in range;
 * more than 16384 columns, named or found, fail the export (the
 * survey refuses at the first one past, before any row is costed).
 * Each cell carries its signal's decimal places (the header's; an
 * older recording's the most its values show) in units
 * (ecuio_display_convert), the head cell "Name (unit)" in the unit
 * shown, with " [key]" after it where two columns of a format 4
 * recording share that head cell; CRLF, no comment line, RFC 4180
 * quotes only where needed.
 * ECUIO_CSV_LONG writes a row a value, a comment line of counts first
 * (pandas: skiprows=1), then time_s,signal,unit,value, and for a
 * format 4 recording a last column, key, the signal's. In both, a text
 * or hex signal's values and a signal keyed as an identification reply
 * are left out unless RAW (never columns); a name, unit or raw text
 * value that starts as a spreadsheet formula does (=, +, -, @, a tab,
 * a CR) fails it, while a number written as recorded, such as -12.5,
 * is exempt. Markers aren't written.
 * ECUIO_EXPORT_FOLDER makes out_path_utf8 a scrubbed copy of the
 * folder (the caller names it; the source's name, which may hold the
 * vehicle's label, is never carried): frames.csv's kept rows as
 * recorded, signals.csv by the CSV's classes, events.log's header and
 * its link, drop, asleep, cond, focus, pick and end lines (the URI's
 * authority as <path>, <address> or <label>, the vehicle's label as
 * <vehicle>, the caller's notes left out, a format 3 cond line by its
 * own host_us and written again from its fields, one that doesn't parse
 * left out; a range opens with the last focus or pick change before it,
 * at its start), markers.csv with its labels as typed (scrubbed, a
 * VIN-shaped token masked as in every file the check masks), latency.csv,
 * signals.json and conditions.json, each file through the check; a file
 * it doesn't know is left out and counted (files_left_out). A range
 * starting after a cond line opens with a held cond line for each
 * condition ON there, from the lines before it, so its events read true
 * alone.
 * Deterministic: the same recording and options give the same bytes.
 * report may be NULL; on any failure it holds zeros but failed_class.
 * ECUIO_OK;
 * ECUIO_ERR_NULL_ARGUMENT for a NULL options or path, a column_count
 * with NULL columns_utf8 or a NULL name among them;
 * ECUIO_ERR_INVALID_ARGUMENT for an unknown format, layout or units, a
 * flag or reserved field this core doesn't know, a to_us other than 0
 * before from_us, a layout field set for another format or for
 * ECUIO_CSV_LONG, an empty column name, a column named twice (by its
 * key and its name too), a column name several signals have (the
 * detail lists their keys), or a column that names a text or
 * identification signal;
 * ECUIO_ERR_NOT_IMPLEMENTED for a format not built;
 * ECUIO_ERR_LOAD_FAILED for a recording it can't read ("frames.csv line
 * 12: ...", never a path; for CSV, a folder with no signals.csv), a
 * file that exists or can't be written, a formula's start, more than
 * 16384 wide columns ("the wide CSV is limited to 16384 columns: pick
 * the columns to keep"), and a failed check (the class's words, never
 * the value).
 */
ecuio_status_t ecuio_export(const ecuio_export_options_t* options,
                            ecuio_export_report_t* report);

/*
 * ecuio_export with a way to stop it (ADR-0054 "an export
 * canceled"): cancel, when not NULL, is asked as each pass over the
 * recording and each file of a folder copy begins and as rows are read
 * within a pass. A nonzero answer ends the call with ECUIO_ERR_CANCELED
 * ("the export was canceled" in the detail): nothing is at out_path_utf8,
 * and the file or folder written under a name of its own beside it is
 * removed, as for any failure. A NULL cancel is ecuio_export. The call
 * itself is one caller's, like ecuio_export; cancel runs on that caller's
 * thread, so what it reads to decide (a flag another thread sets) is the
 * caller's to make safe across threads. cancel must not call back into
 * the export.
 */
ecuio_status_t ecuio_export_with(const ecuio_export_options_t* options,
                                 ecuio_cancel_t cancel, void* user_data,
                                 ecuio_export_report_t* report);

/* What a wide CSV export would write, per row interval */
typedef struct ecuio_export_estimate {
    uint64_t rows;  /* the rows the interval gives */
    uint64_t bytes; /* the file's size, exact */
    uint32_t columns;
    uint32_t flags;       /* zero */
    uint64_t reserved[2]; /* zero; ABI growth space */
} ecuio_export_estimate_t;

#if defined(__cplusplus)
static_assert(sizeof(ecuio_export_estimate_t) == 40,
              "ecuio_export_estimate_t size is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(ecuio_export_estimate_t) == 40,
               "ecuio_export_estimate_t size is ABI");
#endif

/*
 * Sizes the wide CSV export options describe (ECUIO_EXPORT_CSV,
 * ECUIO_CSV_WIDE) for each of the count row intervals in row_ms (0 a
 * row a sweep), in one pass over the recording: out[i] gets the rows,
 * the file's exact size (every cell formatted as the export would
 * write it) and the columns. options->row_ms is ignored and
 * out_path_utf8 may be NULL; nothing is written and the file check
 * doesn't run, so an export can still fail it. ECUIO_OK;
 * ECUIO_ERR_NULL_ARGUMENT for a NULL options, folder, row_ms or out;
 * ECUIO_ERR_INVALID_ARGUMENT as ecuio_export's, for a count of 0 or
 * above 64 (refused before anything is allocated), and for a format or
 * layout other than the wide CSV;
 * ECUIO_ERR_LOAD_FAILED as ecuio_export's.
 */
ecuio_status_t ecuio_export_estimate(const ecuio_export_options_t* options,
                                     const uint32_t* row_ms, uint32_t count,
                                     ecuio_export_estimate_t* out);

/* ecuio_export_estimate with ecuio_export_with's cancel, asked the same
 * way; ECUIO_ERR_CANCELED when it stops the sizing, out zeroed. A NULL
 * cancel is ecuio_export_estimate */
ecuio_status_t ecuio_export_estimate_with(const ecuio_export_options_t* options,
                                          const uint32_t* row_ms,
                                          uint32_t count, ecuio_cancel_t cancel,
                                          void* user_data,
                                          ecuio_export_estimate_t* out);

/* Puts frame index of the caller's frames in *out (zeroed first); nonzero
 * cancels. Called on the caller's thread before ecuio_scrub_frames
 * returns, never later, so a binding can pass a plain foreign function. */
typedef int (*ecuio_scrub_frame_callback_t)(void* user_data, size_t index,
                                            ecuio_frame_t* out);

/* trap: unlike ecuio_export, uncut 27/67/63/76/36 frames are left out too */
/* trap: a torn message is left out on any 15765-4 ID, a request's too */
/*
 * Frames in memory scrubbed as ecuio_export scrubs a recording's (ADR-0054
 * and its appendix "frames in memory"): get is called for each
 * index from 0 to count - 1 in the order the frames arrived, twice, and
 * must give the same frame both times. The frames of ISO-TP messages as
 * they crossed the bus are reassembled first, on their timestamp_us. An
 * identification reply's frames (every segment of a segmented one), a
 * torn message's segments on a diagnostic reply ID and the messages a
 * text or hex def of set applies to (set may be NULL) are left out, and
 * so is a message holding a VIN inside a longer run of letters and
 * digits: keep[i] is 0 for those and 1 for every other frame. Then each kept
 * frame, and each whole message a kept frame carries, is searched for
 * the identity values the left-out replies carry and for VIN-shaped
 * tokens; one match fails it, the same as ecuio_export, with keep all
 * zero and the class in report->failed_class. report: frames kept,
 * left_out by class, made_up 0 (nothing is re-segmented). report may be
 * NULL. ECUIO_OK; ECUIO_ERR_NULL_ARGUMENT for a NULL get, or a NULL keep
 * with a count; ECUIO_ERR_INVALID_ARGUMENT for a flag (none is defined)
 * or a frame whose data_length is past ECUIO_FRAME_DATA_MAX;
 * ECUIO_ERR_CANCELED when get returned nonzero; ECUIO_ERR_LOAD_FAILED
 * for a failed check (the class's words, never the value);
 * ECUIO_ERR_OUT_OF_MEMORY. On any failure keep is all zero.
 */
ecuio_status_t ecuio_scrub_frames(size_t count,
                                  ecuio_scrub_frame_callback_t get,
                                  void* user_data,
                                  const ecuio_signal_set_t* set, uint32_t flags,
                                  uint8_t* keep, ecuio_export_report_t* report);

int ecuio_text_has_vin_shaped(const char* text, size_t length);

/* One frames.csv row as ecuio_recording_read_frames hands it on: the
 * frame (timestamp_us the row's session time, bytes past data_length
 * zero) and the row's host_us. Nonzero stops the read. Called on the
 * caller's thread before ecuio_recording_read_frames returns, never
 * later, so a binding can pass a plain foreign function. */
typedef int (*ecuio_frame_row_callback_t)(void* user_data,
                                          const ecuio_frame_t* frame,
                                          uint64_t host_us);

typedef struct ecuio_frames_read {
    uint64_t rows;      /* handed to the callback */
    uint32_t torn_rows; /* 0 or 1: a last row with no line end, reached
                           and left out (ADR-0049) */
    uint32_t reserved0; /* zero; ABI growth space */
    uint64_t reserved[2];
} ecuio_frames_read_t;

#if defined(__cplusplus)
static_assert(sizeof(ecuio_frames_read_t) == 32,
              "ecuio_frames_read_t size is ABI");
static_assert(offsetof(ecuio_frames_read_t, torn_rows) == 8,
              "ecuio_frames_read_t layout is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(ecuio_frames_read_t) == 32,
               "ecuio_frames_read_t size is ABI");
_Static_assert(offsetof(ecuio_frames_read_t, torn_rows) == 8,
               "ecuio_frames_read_t layout is ABI");
#endif

/*
 * A recording's frames as it recorded them (ADR-0049 "frames
 * read back"): each frames.csv row whose host_us is from_us to to_us,
 * both included (to_us 0: to the end), handed to callback in the file's
 * order, a whole message's row (ECUIO_FRAME_FLAG_REASSEMBLED) as one
 * frame. Nothing is decoded or scrubbed: identification replies come as
 * they were recorded. The range's first row is found by a search on the
 * file's offsets (host_us never goes back in a frames.csv), so a
 * stretch costs its own rows, not the file's. folder_utf8 is the
 * recording's folder, or its frames.csv. summary may be NULL; it counts
 * the rows handed on, whatever the outcome.
 * ECUIO_OK; ECUIO_ERR_NULL_ARGUMENT for a NULL folder or callback;
 * ECUIO_ERR_INVALID_ARGUMENT for a to_us other than 0 before from_us;
 * ECUIO_ERR_CANCELED when the callback returned nonzero;
 * ECUIO_ERR_LOAD_FAILED for a folder with no frames.csv ("the folder
 * has no frames.csv"), one that isn't a Havne frames.csv, or a row it
 * refuses, an earlier host_us than the row before among them
 * ("frames.csv, the row at byte N: ...", never a path);
 * ECUIO_ERR_OUT_OF_MEMORY.
 */
ecuio_status_t ecuio_recording_read_frames(const char* folder_utf8,
                                           uint64_t from_us, uint64_t to_us,
                                           ecuio_frame_row_callback_t callback,
                                           void* user_data,
                                           ecuio_frames_read_t* summary);

/* ecuio_import_options_t.format; append-only */
#define ECUIO_IMPORT_CANDUMP 1u /* can-utils' log (section 4) */
#define ECUIO_IMPORT_CSV     2u /* another logger's signals (section 5),
                                   through its column map */

typedef struct ecuio_import_options {
    uint32_t format;               /* ECUIO_IMPORT_* */
    uint32_t flags;                /* zero */
    const char* in_path_utf8;
    const char* out_folder_utf8;   /* the recording's folder, made here and
                                      refused when it exists */
    const char* interface_utf8;    /* candump: the bus to take; NULL for
                                      the log's only one. NULL for CSV */
    const char* column_map_utf8;   /* CSV: its column map, JSON text
                                      (ADR-0054 "the CSV import
                                      as built"); NULL for candump */
    uint64_t reserved[4];          /* zero; ABI growth space */
} ecuio_import_options_t;

typedef struct ecuio_import_report {
    uint64_t lines;           /* read */
    uint64_t frames;          /* written, error frames among them; 0 for
                                 CSV */
    uint64_t error_frames;
    uint64_t interfaces;      /* the log's, the one taken among them */
    uint64_t utc_start_us;    /* the first frame's or row's time,
                                 microseconds since 1970-01-01 UTC; 0 for
                                 a CSV whose map and times give none */
    uint64_t duration_us;     /* the last frame's or row's time since the
                                 first */
    uint64_t values;          /* CSV: the samples written */
    uint64_t columns_ignored; /* CSV: the header's columns the map
                                 doesn't name */
    uint64_t rows_no_time;    /* CSV: the rows left out for an empty time
                                 cell */
    uint64_t reserved[1];     /* zero; ABI growth space */
} ecuio_import_report_t;

#if defined(__cplusplus)
static_assert(sizeof(ecuio_import_report_t) == 80,
              "ecuio_import_report_t size is ABI");
static_assert(offsetof(ecuio_import_report_t, values) == 48,
              "ecuio_import_report_t layout is ABI");
static_assert(offsetof(ecuio_import_report_t, rows_no_time) == 64,
              "ecuio_import_report_t layout is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(ecuio_import_report_t) == 80,
               "ecuio_import_report_t size is ABI");
_Static_assert(offsetof(ecuio_import_report_t, values) == 48,
               "ecuio_import_report_t layout is ABI");
_Static_assert(offsetof(ecuio_import_report_t, rows_no_time) == 64,
               "ecuio_import_report_t layout is ABI");
#endif

/*
 * Reads options->in_path_utf8 in options->format and writes a recording
 * folder at options->out_folder_utf8 (ADR-0054): frames.csv
 * with each frame as it arrived (never REASSEMBLED), and an events.log
 * header naming the import as its source, the first frame's time as its
 * UTC start, profile raw. It has no signals.csv: its values come from
 * ecuio_recording_open_frames. One recording is one bus: a log with
 * several interfaces takes the one interface_utf8 names, and refuses
 * none named, its detail listing them. A frame stamped up to 100 ms
 * before the one before it takes that one's time (candump stamps on the
 * CPU that received it); further back is refused. The folder is written
 * under a name of its own beside it and renamed once whole, so a failed
 * import leaves none.
 *
 * A CSV (section 5) through options->column_map_utf8: RFC 4180, strict
 * and bounded, checked whole before anything is written; signals.csv
 * with the mapped columns' samples (an empty cell, or one of the map's
 * "missing" texts, no sample; below the header an unquoted cell's spaces
 * and tabs around it are padding, dropped, so " " is empty, and a quoted
 * one's text is kept exactly) and a format 3 events.log whose signal
 * lines are the map's, its utc line the map's start or the file's first
 * time (none for a relative time with no start); no frames.csv. A row up
 * to 100 ms before the one before it takes that one's time; further back
 * is refused. A row whose time cell is empty is left out whole, counted in
 * report->rows_no_time and named in an events.log import line; a file
 * where no row has a time is refused. report may be NULL.
 *
 * ECUIO_OK; ECUIO_ERR_NULL_ARGUMENT for a NULL options or path;
 * ECUIO_ERR_INVALID_ARGUMENT for an unknown format, a flag or reserved
 * field this core doesn't know, a column map given to candump or missing
 * for CSV, or an interface given to CSV; ECUIO_ERR_LOAD_FAILED for a map
 * or line it refuses ("the column map: ...", "line 12: ...", never a
 * path), a log with no frames of the interface, a CSV with no rows, a
 * folder that exists or can't be written.
 */
ecuio_status_t ecuio_import(const ecuio_import_options_t* options,
                            ecuio_import_report_t* report);

/*
 * ecuio_import with a way to stop it (ecuio_cancel_t): cancel, when not
 * NULL, is asked as each pass over the file begins and as its bytes are
 * read. A nonzero answer ends the call with ECUIO_ERR_CANCELED ("the
 * import was canceled" in the detail) and report zeroed: nothing is at
 * out_folder_utf8, and the folder written under a name of its own beside
 * it is removed, as for any failure. A NULL cancel is ecuio_import. The
 * thread and safety rules are ecuio_export_with's.
 */
ecuio_status_t ecuio_import_with(const ecuio_import_options_t* options,
                                 ecuio_cancel_t cancel, void* user_data,
                                 ecuio_import_report_t* report);

/* ecuio_csv_guess_t.flags: TIME_UNIT_KNOWN the map's time has a unit;
 * DECIMAL_COMMA its decimal mark is a comma; PREAMBLE lines above the
 * header are left out (the map's header_row is above 1); TIME_NUMBERS
 * the time column holds plain numbers, which time_unit can give another
 * unit than the guess's */
#define ECUIO_CSV_GUESS_TIME_UNIT_KNOWN 0x00000001u
#define ECUIO_CSV_GUESS_DECIMAL_COMMA   0x00000002u
#define ECUIO_CSV_GUESS_PREAMBLE        0x00000004u
#define ECUIO_CSV_GUESS_TIME_NUMBERS    0x00000008u

typedef struct ecuio_csv_guess {
    uint32_t flags;      /* ECUIO_CSV_GUESS_* */
    uint32_t columns;    /* signals in the map */
    uint32_t left_out;   /* header columns left out ("columns" says why) */
    uint32_t rows_read;  /* the rows below the header the guess read */
    uint32_t map_offset; /* the map's value in the text written: bytes */
    uint32_t map_length; /* from map_offset, its braces included */
    uint64_t reserved[3];
} ecuio_csv_guess_t;

#if defined(__cplusplus)
static_assert(sizeof(ecuio_csv_guess_t) == 48, "ecuio_csv_guess_t size is ABI");
static_assert(offsetof(ecuio_csv_guess_t, map_offset) == 16,
              "ecuio_csv_guess_t layout is ABI");
static_assert(offsetof(ecuio_csv_guess_t, reserved) == 24,
              "ecuio_csv_guess_t layout is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(ecuio_csv_guess_t) == 48,
               "ecuio_csv_guess_t size is ABI");
_Static_assert(offsetof(ecuio_csv_guess_t, map_offset) == 16,
               "ecuio_csv_guess_t layout is ABI");
_Static_assert(offsetof(ecuio_csv_guess_t, reserved) == 24,
               "ecuio_csv_guess_t layout is ABI");
#endif

/*
 * Guesses a CSV file's column map from its header (ADR-0054
 * "a column map guessed from the header") and writes one JSON text:
 *
 *   {"map": {...}, "columns": [{"column": "<header text>", "used": true},
 *    {"column": ..., "used": false, "why": "<words>"}, ...],
 *    "notes": ["<a line>", ...]}
 *
 * "map" is a column map (havne_column_map 1) that ecuio_import takes as
 * it is; core checks it before handing it out. Its byte range in the text
 * this call wrote is report->map_offset and map_length: that slice alone
 * is complete JSON, to print, save or pass as column_map_utf8. Imports
 * nothing and writes no file; the same file always gives the same text.
 * It reads the first 1000 rows within 1 MiB for the header, then up to
 * 200 rows or 64 KiB below it. Notes and words name columns by the
 * header's text without its padding (the map's column keeps it exactly),
 * never a cell's value or the file's path.
 *
 * A time column of numbers takes time_unit ("s", "ms" or "us") when it
 * is given, else the unit its header names ("Time (s)", "[ms]"); with
 * neither, a column named as a time whose cells are all whole numbers is
 * read as "ms", the convention of loggers that name no unit, and a note
 * says so (TIME_UNIT_KNOWN set: a front end shows the unit, changeable,
 * by TIME_NUMBERS); a first column that only rises, or a time with
 * fractions, has no unit until time_unit gives one. ISO 8601 times with
 * their offset are "iso8601" whatever time_unit says. Any other time
 * (ISO 8601 with no offset, times of day, cells not all times) needs a
 * column map with the zone (or the date and offset): no time_unit gives
 * it a unit, and TIME_NUMBERS is clear. The start is never guessed.
 *
 * map_out and cap follow ecuio_serial_ports' contract: on ECUIO_OK
 * *needed is the text's length plus its NUL; the text is written only
 * when cap holds it all (otherwise map_out, when cap > 0, is ""), and cap
 * 0 with a NULL map_out asks the size. On any failure, the arguments'
 * refusals too, *needed (when not NULL) is 0, the report zero and
 * map_out, when not NULL with cap > 0, "". report may be NULL.
 *
 * ECUIO_OK; ECUIO_ERR_NULL_ARGUMENT for a NULL path or needed, or a NULL
 * map_out with a cap; ECUIO_ERR_INVALID_ARGUMENT for a time_unit not "s",
 * "ms" or "us"; ECUIO_ERR_LOAD_FAILED, the detail saying why, for a file
 * that can't be opened or read, one whose first 1152 KiB hold no line
 * end, or one with no header row, no time column or no column of values
 * ("line 12: ..." where a line is at fault).
 */
ecuio_status_t ecuio_import_csv_guess(const char* path_utf8,
                                      const char* time_unit, char* map_out,
                                      size_t cap, size_t* needed,
                                      ecuio_csv_guess_t* report);

/* --- The health report (ADR-0054 "the health report as
 * built") ------------------------------------------------------------ */

/* ecuio_health_options_t.format; append-only */
#define ECUIO_HEALTH_JSON 1u /* one JSON object, "havne_health": 1 */
#define ECUIO_HEALTH_TEXT 2u /* the same facts as plain text */

/* ecuio_health_report_t.flags */
#define ECUIO_HEALTH_VIN_DECODED 0x00000001u /* a VIN was read: the
                                                vehicle's model year and
                                                make are its decode's */
#define ECUIO_HEALTH_BASELINE_READ 0x00000002u /* the baseline was read */

/* POD, 32 bytes: a session's newest value of one def, as the caller
 * holds it (core keeps none), its age by the caller's clock */
typedef struct ecuio_health_value {
    uint32_t def_id;   /* the session's set's def */
    uint32_t flags;    /* zero */
    double value;      /* in the def's unit, as decoded */
    uint64_t age_us;   /* from its decode to the report's time */
    uint64_t reserved; /* zero */
} ecuio_health_value_t;

/* The scalars first and the pointers last, so every offset but the
 * pointers' is the same on either width; the baseline's pointer sits in
 * a union of eight bytes, which keeps it at 48 on either width too */
typedef struct ecuio_health_options {
    uint32_t format;            /* ECUIO_HEALTH_* */
    uint32_t flags;             /* zero */
    uint32_t units;             /* ECUIO_UNITS_*: the values' system */
    uint32_t latest_model_year; /* for the VIN's decode: this year + 1,
                                   as the front ends pass it; 0 none */
    uint64_t from_us;           /* a recording's range, host_us as the
                                   export's; 0 and 0 is all of it, and
                                   a session's must be */
    uint64_t to_us;
    uint64_t utc_us;            /* the report's time, microseconds since
                                   1970 UTC, the caller's; 0 writes none */
    uint32_t value_count;       /* entries of values; 0 for a folder */
    uint32_t reserved0;         /* zero */
    union {
        const char* baseline_folder_utf8; /* the vehicle's baseline
                                             recording's folder, NULL or
                                             "" for none: the report
                                             names it, never by its
                                             folder */
        uint64_t baseline_room;           /* its place on either width */
    };
    uint64_t reserved[3];       /* zero; ABI growth space */
    ecuio_session_t* session;   /* the source: a live session, or */
    const char* folder_utf8;    /* a recording's folder */
    const ecuio_health_value_t* values; /* a session's newest values, or
                                           NULL with value_count 0 */
    const char* out_path_utf8;  /* the file to write, refused when it
                                   exists: written under a name of its
                                   own beside it, renamed into place
                                   once checked */
} ecuio_health_options_t;

typedef struct ecuio_health_report {
    uint32_t ecus;          /* ECUs written */
    uint32_t codes;         /* trouble codes written, every list */
    uint32_t values;        /* key values written */
    uint32_t since_cleared; /* the since-the-codes-were-cleared values */
    uint64_t left_out[8];   /* by ECUIO_EXPORT_LEFT_OUT_*: the
                               identification items whose text is left
                               out (IDENTIFICATION) */
    uint32_t failed_class;  /* the check's, as the export report's */
    uint32_t flags;         /* ECUIO_HEALTH_VIN_DECODED */
    uint64_t reserved[4];   /* zero; ABI growth space */
} ecuio_health_report_t;

#if defined(__cplusplus)
static_assert(sizeof(ecuio_health_value_t) == 32,
              "ecuio_health_value_t size is ABI");
static_assert(offsetof(ecuio_health_value_t, age_us) == 16,
              "health value age_us offset is ABI");
static_assert(offsetof(ecuio_health_options_t, utc_us) == 32,
              "health options utc_us offset is ABI");
static_assert(offsetof(ecuio_health_options_t, baseline_folder_utf8) == 48,
              "health options baseline_folder_utf8 offset is ABI");
static_assert(offsetof(ecuio_health_options_t, session) == 80,
              "health options session offset is ABI");
static_assert(sizeof(ecuio_health_report_t) == 120,
              "ecuio_health_report_t size is ABI");
static_assert(offsetof(ecuio_health_report_t, failed_class) == 80,
              "health report failed_class offset is ABI");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(ecuio_health_value_t) == 32,
               "ecuio_health_value_t size is ABI");
_Static_assert(offsetof(ecuio_health_value_t, age_us) == 16,
               "health value age_us offset is ABI");
_Static_assert(offsetof(ecuio_health_options_t, utc_us) == 32,
               "health options utc_us offset is ABI");
_Static_assert(offsetof(ecuio_health_options_t, baseline_folder_utf8) == 48,
               "health options baseline_folder_utf8 offset is ABI");
_Static_assert(offsetof(ecuio_health_options_t, session) == 80,
               "health options session offset is ABI");
_Static_assert(sizeof(ecuio_health_report_t) == 120,
               "ecuio_health_report_t size is ABI");
_Static_assert(offsetof(ecuio_health_report_t, failed_class) == 80,
               "health report failed_class offset is ABI");
#endif

/*
 * A car's health as one scrubbed file (ADR-0054 "the health
 * report as built"), in ECUIO_HEALTH_JSON or ECUIO_HEALTH_TEXT, which
 * hold the same facts: the source (the session's URI as the folder
 * export scrubs it, its backend and profile; no vehicle label, no
 * adapter versions), the vehicle (its VIN's decode: model year, make,
 * whether the check digit matched; never the VIN), the inspection
 * (ecuio_diag_inspect over every ECU for that model year, the rule for
 * none when no VIN was read), each ECU's readiness, codes with their
 * titles, freeze frame, the since-the-codes-were-cleared values
 * (Service 01 PIDs 21, 30, 31, 4D and 4E, whenever given) and its
 * identification items by name and outcome (their text left out), then
 * the key values: the set's ranked signals (plot_rank above 0, numbers
 * and enumerations) among the values given, in rank order. With a
 * baseline_folder_utf8, the report names the vehicle's baseline
 * recording from its events.log: its start (UTC), length, profile and
 * backend, and whether the report's own recording is it (the same
 * start); one that can't be read says so and the report is still
 * written. From a
 * recording's folder, each ECU's reports are rebuilt from its replies in
 * frames.csv that end in the range (an ECU: a reply ID with a positive
 * diagnostic or identification reply; the last of each kind; one with
 * none "not recorded"), and the values are the set's (its signals.json,
 * else its uds-generic DIDs, else its profile) in force at the range's
 * end, from signals.csv or, with none, decoded from frames.csv, each aged
 * from that end; a recording with no frames.csv has no ECU and says so.
 * The file is checked for the identification texts and the VIN's shape
 * before it's renamed into place; a match fails it with its class.
 * Deterministic: the time and each value's age are the caller's, or the
 * recording's. report may be NULL; a report not written counts nothing
 * but a failed check's class.
 * ECUIO_OK; ECUIO_ERR_NULL_ARGUMENT for a NULL options or out path;
 * ECUIO_ERR_INVALID_ARGUMENT for an unknown format or units, a flag or
 * reserved field this core doesn't know, a session and a folder both or
 * neither, NULL values with a count, values with a folder, a value's
 * flags or reserved nonzero, a nonzero to_us before from_us, a range
 * (from_us or to_us nonzero) with a session, whose values are its
 * newest; ECUIO_ERR_LOAD_FAILED for a folder with
 * neither frames.csv nor signals.csv, a row the reader refuses
 * ("frames.csv line N: ..."), a range that starts after the recording
 * ends, a file that exists or can't be written, or
 * a failed check (its words in the detail, never a value or a path);
 * the reader's own codes for a recording that changes while it's read.
 */
ecuio_status_t ecuio_health_export(const ecuio_health_options_t* options,
                                   ecuio_health_report_t* report);

/*
 * ecuio_health_export with a way to stop a recording's report
 * (ecuio_cancel_t): cancel, when not NULL, is asked as each pass over the
 * recording's frames.csv and signals.csv begins and as their rows are
 * read. A nonzero answer ends the call with ECUIO_ERR_CANCELED ("the
 * report was canceled" in the detail) and report zeroed, before anything
 * is written. A session's report reads no file and never asks. A NULL
 * cancel is ecuio_health_export. The thread and safety rules are
 * ecuio_export_with's.
 */
ecuio_status_t ecuio_health_export_with(const ecuio_health_options_t* options,
                                        ecuio_cancel_t cancel, void* user_data,
                                        ecuio_health_report_t* report);

#ifdef __cplusplus
}
#endif
#endif /* ECUIO_RECORDING_H */
