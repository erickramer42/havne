# Recording container decisions

The one indexed, compressed file that follows a recording's folder, and how it holds a bus's frames beside their decoded values.

## ADR-0088: The recording container: one indexed, compressed file, raw frames beside their decoded values

**Status:** Accepted as a design (2026-12-24); nothing of it is built, and its sizes are reckoned, not measured
(the last item gates them). Built, it amends ADR-0017 (what a recording is on disk), ADR-0049 sections 1, 2, 5,
7 and 8 (the files written, the open, the torn tail, the deferral) and ADR-0023 (what `replay://` opens).
Formats 1 to 4 stay readable. ADR-0096 (designed, not built) amends the frame record here: a K-line frame's ID is
the key `0x40000000 | address`, past 29 bits, flagged `ECUIO_FRAME_FLAG_KLINE`.

**Context:** A recording is a folder of text files. A classic frame is a `frames.csv` row of about 55 bytes, so
a saturated 500 kbit/s bus (about 4,000 frames/s) writes about 800 MB an hour and reaches FAT32's 4 GiB limit in
about five. A diagnostic session at tens of frames a second never came near that; listening to the whole bus
will. A value is 12 digits of text joined to its frame by `host_us` alone, a row has no place for the frame's
`channel_id` (which two channels heard at once need), an open reads every row of `signals.csv`, and nothing
notices a damaged byte in the middle of a file. ADR-0049 section 8 deferred a container, and the freeze locks
the recording format, so the container is decided before it.

**Decision:**
- **One file per recording,** `<yyyyMMdd-HHmmss>[-n][ <label>].havnerec`, named and created by core where the
  folder was (ADR-0049 section 2); an armed recorder's window is a file of its own. It is format 5 of the one
  format number (`ECUIO_RECORDING_FORMAT_CONTAINER`), its header's first line `ecuio session recording, format 5
  (ADR-0088)`. Fixed fields are little-endian; integers in records are LEB128 varints of at most 10 bytes,
  zigzag where signed.
- **Chunks, appended only.** After 8 magic bytes (`HAVNEREC`) the file is chunks, each a 32-byte head and a
  payload. The head: a 4-byte marker (`HVCK`), `kind` (16 bits), `codec` (8 bits: 0 stored, 1 an LZ4 block), a
  zero byte, the stored size and the raw size (32 bits each), the first record's `host_us` (64 bits), the record
  count (32 bits) and a CRC-32C over the head before it and the stored payload. A payload is at most 1 MiB raw,
  a `file` chunk's at most `ECUIO_SIGNAL_SET_MAX_BYTES` plus 4 KiB. The writer closes a `data` chunk at 64 KiB
  raw or one second, whichever comes first.
- **Kinds.** `head` (1): the header lines of ADR-0049 section 2 as text, once, first. `data` (2): frame and
  value records. `events` (3), `markers` (4) and `timing` (5): the lines `events.log`, `markers.csv` and
  `latency.csv` hold today, as that text, so each keeps one grammar and one parser in both forms (ADR-0042's two
  writers still cannot drift). `file` (6): a named file whole, with its SHA-256 (`signals.json`,
  `conditions.json`). `index` (7).
- **Records in a `data` chunk.** A record is its length, its type, then its fields. A frame (type 1): `host_us`
  as the unsigned step from the frame before it (so order holds by construction), `timestamp_us` as the signed
  step from that frame's (a chunk's first frame takes both steps from the head's `host_us`, so a chunk decodes
  alone), `arbitration_id`, `flags`, `channel_id`, the data length and the used bytes. A value follows the frame
  it was decoded from, as the ring holds them (ADR-0049): a number (type 2) is the signal's index among the
  header's `signal` lines and the double's 8 bytes; a text (type 3) is the index and the text's bytes. So a
  value names its frame by position, a number is exact where the folder kept 12 digits, and a frame and its
  values share one chunk, whole or not at all. A classic 8-byte frame is about 20 bytes before LZ4 and a number
  about 12.
- **A reader skips what it does not know:** a chunk of an unknown kind by its stored size, a record of an
  unknown type by its length, and bytes past the fields it knows in a known record by the same length; it counts
  each in the recording's info. Unknown header keys and event kinds are skipped as now (ADR-0049 section 2,
  ADR-0083). A later release therefore adds a kind, a record type or a field at a record's end under format 5: a
  sent frame, per-request timing, a field kept out of shared files. A scrubbed export leaves out what it does
  not know and counts it (ADR-0054 section 1); a raw copy keeps it. A new codec, or a known field that changes,
  is a new format number, and a reader refuses a number it does not know.
- **The index.** Close appends an `index` chunk (24 bytes a chunk: its offset, first `host_us`, kind and record
  count) and then 16 last bytes, the index's offset and `HAVNEIDX`. A file without them (still being written, or
  its writer died) is indexed by walking the heads: 32 bytes read a chunk, no payload. An entry is checked
  against the head it points at before that chunk is used. A time range is a binary search on the index, then
  only the chunks it names; `replay://`'s `from` and `to` and `ecuio_recording_read_frames` seek that way.
- **The reader's ABI does not change.** `ecuio_recording_open`, the queries, the find, the check, the export and
  `replay://` take a container's path where they take a folder's and answer in the same structs; a folder or a
  `frames.csv` path reads as now, so the committed replay fixtures stay text. Open reads the index, `head`,
  `events`, `markers` and `file` chunks, then builds its per-second summaries in one pass over `data` (section
  5's memory rule stands). A replay reads a chunk at a time and carries `channel_id`.
- **Torn tails and damage.** A last chunk that is short or fails its CRC is dropped and counted, as section 7's
  torn row is. The writer syncs after a chunk closes, every 2 s as now: a power cut still loses at most 2 s, a
  crash of the process at most the open chunk (1 s, where the folder's flush lost 100 ms). A chunk damaged in
  mid-file is refused by its offset, never a path; the chunks around it still read, and a walk finds the next
  head by its marker and a CRC that passes.
- **The writer.** The worker's path and the ring are as they were, so ADR-0049's cost gates stand; the writer
  thread turns ring records into `data` records and compresses there. LZ4's block format comes from upstream
  `lz4.c`, vendored and pinned by SHA-256 as WAMR is, and CRC-32C is a table in core. A failed write ends the
  recording and the session runs on (ADR-0049 section 3); what was synced stays readable.
- **Untrusted input.** Every size, count, offset and varint is bounds-checked before it is used. A raw size over
  its cap, or a block that does not decode (`LZ4_decompress_safe`) to exactly its raw size, is a bad chunk; a
  step that overflows, a data length past `ECUIO_FRAME_DATA_MAX` or a signal index past the table is a bad
  record. The walk, the record parser, the index and the decode each get a fuzz target.
- **Migration.** Nothing is converted unasked: a recording is evidence. The reader, the check, the export and
  `replay://` keep reading formats 1 to 4, and ADR-0049 section 8's promise about the CSVs stands for them.
  `havne-cli export <recording> <out> --format container` (`ECUIO_EXPORT_CONTAINER`; the Recordings page's
  "Pack") writes a container from either form, scrubbed unless `--raw`. A raw one made from a folder has
  `channel_id` 0 and each value's double from its 12 digits; it is read back and every row compared with the
  folder's before the rename, and the folder is left for the person to remove. `--format folder` is the way back
  to text, and the CSV export stays the way into a spreadsheet.
- **Steps, and what gates the number.** (1) The reader, the export both ways, the fuzz targets and a round-trip
  test. (2) The recorder writes a container when asked (`ECUIO_RECORD_CONTAINER`, `--container`, a Settings
  choice); listening to the whole bus requires it. (3) Core writes only the container and the folder writer is
  removed, in the last release before the freeze, once a car run's container exports to a folder that passes the
  frames check and replays frame for frame. Before step 3, measured on the car runs on file and on a generated
  hour of a saturated classic bus (a looped fixture flatters LZ4): a container is at most a quarter of its
  folder's bytes, `bench_bridge --record`'s cost gates hold, and the saturated hour opens in 2 s on the desktop.
  A miss changes the design before the freeze (a stronger codec, stored summaries), never after.

**Why:** One file is one thing to copy, share, hash and delete, and chunks give what a folder of text cannot:
compression, a check on every byte, a seek by time and room for kinds an older reader steps over. Records in the
ring's order keep each value with its frame, and the small text streams stay text so nothing has two grammars.
Refused: MDF4 as the native format (a large standard to write, read and fuzz; it stays an export for other
tools); SQLite (ADR-0049: a core dependency, and its pages are not an append that a power cut tears cleanly); a
zip of the folder (ADR-0052's deflate reader to fuzz, no seek into a row, still text inside); compressing each
CSV (12-digit values, no `channel_id`, no skip rule); zstd (a better ratio for many times the code in core; the
gate decides); a codec of our own; each payload XORed with its ID's last (state in every reader; a later format
if the gate asks); frames and values in chunks of their own (a better ratio, but the pairing needs an ordinal to
rejoin); stored per-second summaries (derived data the freeze would lock; a later kind can add them); a side
index file (ADR-0049: a second format); fixed-width records (about twice the bytes before LZ4); converting old
recordings at start (evidence rewritten unasked); keeping both writers (the drift ADR-0049 ended).

**Note (2026-12-25), `channel_id` is the bus:** a frame record's `channel_id` is the index of the bus that
heard the frame, as `ecuio_frame_t` defines it, and the freeze locks that meaning. It is never a module's or a
responder's index: ADR-0095 gives each responder of a functional ask a channel of the session's own, a module
index, and a reader tells responders apart by the frame's arbitration ID alone. A session on one bus writes 0,
so a field that later meant a module would be a new format number (the reader rule above).
