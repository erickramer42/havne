# Contributing to Havne

Thanks for your interest in improving Havne. This document explains where
to start, how to report problems, propose changes, and get a contribution
accepted.

Havne is a one-maintainer project built deliberately: an append-only C ABI, a
Qt-free core, ADRs for every architectural decision, and a tiered test suite.
Contributions that respect those constraints land quickly. Contributions that
fight them won't land at all.

By taking part you agree to the [Code of Conduct](CODE_OF_CONDUCT.md).

## Where to start

Read [docs/architecture.md](docs/architecture.md) first: it is a short map
of how the parts fit together and why, and each section points to the
document that holds the detail. Then, by what you want to do:

| You want to... | Read |
|---|---|
| Know what works, what's broken and what's planned | [README.md](README.md): "At a glance", "Known issues", the roadmap |
| Find something to work on | The [README](README.md)'s Known issues and roadmap, and [docs/testing.md's gaps](docs/testing.md#gaps-in-detail) |
| Build it and run the tests | [docs/development.md](docs/development.md): "Toolchain", "Build configurations", "Running tests", "Troubleshooting" |
| Understand why something is built the way it is | The [ADR index](docs/adr/README.md). Search it before proposing a change: the decision, and the alternatives it turned down, may already be written up |
| Change the core, a transport or the C ABI | architecture.md's "Sessions, profiles and decode", the public headers in `core/include/ecuio/` (each documents its contract), [ADR-0007](docs/adr/transports.md) (transports by URI) and [ADR-0016](docs/adr/signals.md) (the def layout) |
| Add a PID or a profile | [ADR-0013](docs/adr/requests.md) (profiles), [ADR-0015](docs/adr/requests.md) (how a def's mux key becomes a request), and architecture.md's note on the pairs that must change together. Check a PID's formula against a public SAE J1979 table, never from memory: the fakes answer from the same assumption, so the tests can't catch a wrong one |
| Work on J2534 | [docs/j2534.md](docs/j2534.md), then ADRs [0010](docs/adr/j2534.md), [0014](docs/adr/j2534.md) and [0025](docs/adr/j2534-backend.md) |
| Work on ELM327 adapters or Bluetooth | [docs/elm327.md](docs/elm327.md), then [ADR-0026](docs/adr/elm327.md) and [ADR-0028](docs/adr/app-streams.md) |
| Work on the UI | architecture.md's "The UI layer", [ADR-0005](docs/adr/core.md) (10 Hz updates), the QML tests in `tests/qml/` |
| Work on Android | [ADR-0028](docs/adr/app-streams.md), [ADR-0029](docs/adr/releases.md), [docs/mobile-build.md](docs/mobile-build.md); the signed release APK: [ADR-0030](docs/adr/releases.md) and [docs/packaging.md](docs/packaging.md) |
| Know how a change is verified | [docs/testing.md](docs/testing.md): the tiers, each verified behavior with its test, and the gaps |
| Fuzz a parser | [docs/testing.md](docs/testing.md), the fuzzing section |
| Report a security problem | [SECURITY.md](SECURITY.md), privately; the threat model is [docs/security-assurance.md](docs/security-assurance.md) |
| See what real hardware has confirmed | [docs/bench.md](docs/bench.md), "BENCH prep" |

## Reporting a bug

Open a [GitHub Issue](https://github.com/erickramer42/havne/issues) with:

1. The Havne version (or commit) and your OS (and Android version, on a
   phone).
2. What you expected, and what happened instead.
3. How you connected: the URI (Settings shows it), the adapter, and the
   vehicle, if a session is involved.
4. The activity log's lines around the problem (the Activity page). A failed
   connect's line says why it failed, and the "Session:" line says what
   the session ran on.

Two logs help with adapter problems: the ELM327 wire log
(`ecuio-elm327.<date>.log`) and the J2534 surrogate's session log
(`ecuio-surrogate.log`), both in the system's temporary folder.

**Never paste raw session recordings, logs, or screenshots without
scrubbing them first.** They can carry your VIN, your ECU's calibration
IDs and serial numbers, an adapter's serial number or Bluetooth address,
and file paths with your account name in them. See
[Handling vehicle data](#handling-vehicle-data), or describe the contents
instead.

A security problem goes through [SECURITY.md](SECURITY.md), not an issue.

Feature requests are welcome too, but see [Scope](#scope) first.

## Reporting on hardware

A report from another vehicle or adapter is useful even when everything
works: open an issue with the adapter, the vehicle's protocol (CAN, 11-bit or
29-bit, its bit rate), what you ran, and what the activity log said, scrubbed
as below. The runsheet in [docs/bench.md](docs/bench.md) lists the
assumptions only hardware can confirm. Attach nothing raw to a pull request.
Keep to Havne's own requests, clear codes only on a car whose codes you've
read and mean to clear, and stop if a module behaves unusually
([DISCLAIMER.md](DISCLAIMER.md)).

## Governance

Havne is a single-maintainer project (benevolent dictator). Eric Kramer
(@erickramer42) is the owner and lead developer and holds every role: scope,
architecture, merges, releases, security reports, CI and repository settings.
Proposed changes are discussed in GitHub issues, reviewed through pull
requests, which branch protection requires an automated reviewer to approve,
and decided by the maintainer, who merges; architectural decisions are recorded
as ADRs in `docs/adr/`.

## Scope

Havne **reads, and clears trouble codes**: its request engine sends OBD-II
Services 01, 02, 03, 07, 09 and 0A and UDS Service 0x22
(ReadDataByIdentifier), and refuses any other service
([ADR-0015](docs/adr/requests.md),
[ADR-0037](docs/adr/diagnostics.md)). OBD-II Service 04,
which clears trouble codes, goes out by one path only, behind a gate
([ADR-0038](docs/adr/diagnostics.md)). There is no code
that writes or flashes (see [DISCLAIMER.md](DISCLAIMER.md)). The
[roadmap](README.md) puts the write path (security access,
flashing) at 1.0 and later, through manufacturer plugins, and that needs
an ADR before any code. Proposals in these directions are worth
discussing in an issue first: they carry regulatory weight (emissions law,
warranty, effects on safety systems) that must be designed for, not bolted
on.

## Building

The toolchain, Qt, every build configuration and the verify script are in
[docs/development.md](docs/development.md) ("Start here"). The core alone
(`-DHAVNE_BUILD_CORE_ONLY=ON`) needs no Qt: most core and transport work can
be done and tested that way, as CI's Ubuntu job does. Android:
[docs/mobile-build.md](docs/mobile-build.md).

The build validates that the core never links Qt, and CI runs the tests on
Windows, macOS and Linux, core under ASan/UBSan, the fuzzers, clang-tidy,
CodeQL, the load test and the mobile cross-builds ([docs/ci.md](docs/ci.md)).
**A pull request that isn't green on CI won't be merged.** If CI fails on your
change, check whether it's the code or the toolchain before assuming either.

## Conventions your change must respect

The project's architecture is enforced, not aspirational. The full rules live
in [docs/architecture.md](docs/architecture.md), with the transports'
specifics in [docs/j2534.md](docs/j2534.md) and
[docs/elm327.md](docs/elm327.md), and the build and test workflow in
[docs/development.md](docs/development.md); the ones that reject most outside
contributions:

- **The C ABI is the only boundary.** Public headers in `core/include/ecuio/`
  compile as strict C. Enum values, status codes and opcodes are append-only:
  never renumber, reuse, or remove one. Breaking changes need `feat!:`; a
  change to the signal-definition layout also bumps `ECUIO_SIGNAL_SET_LAYOUT`
  ([ADR-0016](docs/adr/signals.md)). Every public name
  carries the core's prefix (`ecuio_`, `ECUIO_`); the product's name appears
  only where a user or builder sees it.
- **Core never includes or links Qt.** Decoding, scaling and units live in
  core; the UI receives final display values. A Qt include in `core/` fails CI.
- **Reads by construction, and one clear.** Every request enters the engine
  through one function that refuses any service but the reads (0x01, 0x02,
  0x03, 0x07, 0x09, 0x0A and 0x22), and a `static_assert` keeps 0x04 out of
  every list. The one path that sends 0x04, which clears trouble codes, is a
  channel's clear ([ADR-0038](docs/adr/diagnostics.md)): the
  report saved first, the user's confirmation, the engine seen stopped or the
  user's word on it, and once more on a moving vehicle. A
  change that sends anything else, or reaches 0x04 another way, is a scope
  change (above), not a patch.
- **Know your thread.** Frame callbacks run on the transport's worker thread:
  they must not block, and must never close or destroy their session (both
  join that thread). No worker allocates per frame, and tests count it. The
  bridge's frame callback touches only atomics and posts the frame to the GUI
  thread, and its values callback holds one short lock while it stages values
  for the GUI thread's 100 ms tick; the rest of the bridge runs on the GUI
  thread. Slow calls (a driver's connect and disconnect, a port's open) run on
  threads of their own, so the GUI never waits on them.
- **Transports encode, never decode.** The URI selects the transport
  (`mock://`, `replay://`, `elm327://`, `j2534://` on Windows);
  everything else is rejected.
- **ABI-breaking or architectural changes need an ADR** under `docs/adr/`
  before the code ([the index](docs/adr/README.md) says how to add one). Look
  at the existing ones first; your change may already have one.

## Coding standards

Each primary language has a named guide. Contributions must generally comply
with the guide for the language they touch.

- **C and C++** (`core/`, `surrogate/`, `app/`, `tests/`): the LLVM style as
  configured in [.clang-format](.clang-format), which records the project's
  deviations from LLVM (4-space indent, a function's brace on its own line,
  pointer-left, includes left in written order, comments not reflowed).
  Format the lines you change with `git clang-format`; the tree predates the
  file and is not being reformatted wholesale.
- **C ABI headers** (`core/include/ecuio/`): the [SEI CERT C Coding
  Standard](https://wiki.sei.cmu.edu/confluence/display/c/) as the reference
  for the strict-C headers: fixed-width types, no dynamic allocation, no
  undefined behavior.
- **QML and JavaScript** (`app/qml/`): [Qt's QML Coding
  Conventions](https://doc.qt.io/qt-6/qml-codingconventions.html).
- **CMake**: the conventions already in the tree: lower-case commands,
  target-scoped properties, comments explaining why rather than what.
- **Portability:** everything is C++17, and CI compiles it with GCC, MSVC and
  AppleClang. Code that builds on one isn't necessarily portable:
  [docs/development.md](docs/development.md)'s "Portability traps" lists
  the ones that have bitten (designated initializers, Annex K functions,
  implicit int-to-enum conversions).

Beyond formatting: every first-party target builds at zero warnings, and
`core/`, `surrogate/`, `cli/` and `app/` pass clang-tidy
([docs/development.md](docs/development.md), "Everyday tools"). Comments and
committed docs describe the present and explain why: change history belongs
in the commit message, and a Known Issue is cited by number only while it's
open in the README.

## Input validation

Anything a session takes from outside is checked before it is used, and
anything unrecognized is refused, never guessed at. A change that adds an
input adds its check, a test that the check refuses, and, for parsers of
arbitrary bytes or text, a fuzz harness ([docs/testing.md](docs/testing.md)).
The threat model is [docs/security-assurance.md](docs/security-assurance.md).

- **URIs:** `mock://`, `replay://`, `elm327://` and `j2534://` only, with
  one strict query grammar (`core/src/uri_query.h`): an unknown key, a
  malformed value or an unknown profile is refused at session create, before
  any DLL loads or any port opens.
- **Ports and sockets:** an `elm327://` port is `COM1` to `COM255` on
  Windows and a `/dev/` path elsewhere, a dotted IPv4 address and port (never
  a host name), or the name of a stream the app registered (ADR-0028). An
  adapter's answers go through a pure, fuzzed parser that bounds every line.
- **Vendor DLLs:** an absolute path and a Windows DLL by its PE header,
  before any surrogate starts.
- **Frames and recordings:** a frame holds up to `ECUIO_FRAME_DATA_MAX`
  payload bytes and a longer message is cut and flagged; a replay row that
  doesn't parse refuses the recording, naming the line but never the path.
- **Signal definitions:** `ecuio_profile_register` runs the set validator
  ([ADR-0016](docs/adr/signals.md)).

## Testing

Tests are tiered ([docs/testing.md](docs/testing.md)): unit, bridge, QML,
HARNESS (the J2534 stack and the ELM327 transport against in-tree fakes),
cross-arch, fuzzing, the load test, smoke, and BENCH or Vehicle. A change is
only done when tested at the right tier. You can run the first four through
ctest, and the fuzzers as docs/testing.md describes. Cross-arch is
maintainer-run, and BENCH and Vehicle sessions need real adapters and a car:
don't attempt them in a PR, describe what needs hardware verification instead
(and see [Reporting on hardware](#reporting-on-hardware) for a report of your
own).

Changes to timing, threading, callbacks or streaming state need at least a
Bridge- or HARNESS-tier test even if a unit test passes: the unit test proves
the logic, not the timing. A new test should fail without the change it
pins; try it against the old code before relying on it.

## Commit messages

Conventional Commits with a scope, the subject starting with a verb after
it: `feat(core): add mux keys up to 3 bytes`, `fix(bridge): sort the Log table
by arrival`. In use: `core`, `bridge`, `j2534`, `j2534-surrogate`, `elm327`,
`obd2`, `ui`, `app`, `android`, `fuzz`, `windows`; `ci:` goes without one,
and `docs:` takes one where it helps (`docs(adr)`, `docs(bench)`).

Keep commits terse: the subject line says what, a short body says why, and
`BREAKING CHANGE:` footers where applicable. ABI-breaking changes use `feat!:`.

## Pull requests

1. Discuss anything non-trivial in an issue first.
2. Branch from `main`, one topic branch for each related batch of work, and
   keep the diff small: a PR that mixes refactors with behavior changes will
   be asked to split. Work that isn't finished merges behind a flag that is
   off by default.
3. Keep code comments to the minimum: none unless the code cannot say it
   (a trap, a constraint, a non-obvious reason), and then one line. Don't
   add file headers.
4. Update what the change touches: docs/testing.md,
   a `changelog.d/<branch-slug>.txt` fragment if a user would notice the
   change (`### Added`, `### Changed` or `### Fixed` followed by `- ` bullets
   like CHANGELOG.md's; `python3 scripts/changelog.py check` validates it;
   never edit CHANGELOG.md's "Unreleased" in a PR), and an ADR for a new decision (a changed one is rewritten in
   place). Files that must change together are named in
   docs/architecture.md (the mock encoder and its signal defs; the `obd2`
   defs and the fakes' canned replies in `tests/fakes/fake_ecu.h`).
5. Rebase onto `main` before requesting review. PRs are squash-merged, so
   the PR's title and description become the commit.

Every PR, from a fork or not, needs the approval of the automated reviewer
that `.github/CODEOWNERS` names, and the maintainer then merges it, so allow
time for the merge.

## Handling vehicle data

Havne's domain produces data that never belongs in a public repository:
VINs, calibration IDs, ECU and adapter serial numbers, adapter Bluetooth and
MAC addresses, absolute local paths, user and machine names. Before
committing or attaching anything captured from a session (logs, recordings,
screenshots, bench notes), scrub it or use placeholders (`<VIN>`, `<CALID>`,
`<serial>`, `<BT address>`, `D:/…/build`), keeping the rest of each line so
it still reads as evidence. Where they hide:

- **The activity log's identity line** (`ECU 0x7E8 identity: VIN …`) and a
  recording's `events.log`, which holds the same lines.
- **Hex dumps:** an ELM327 wire log or a frame log holds the identification
  replies as hex (`49 02` is the VIN, `49 04` the calibration ID, `62 F1 xx`
  the ECU's serials), which a search for a VIN's shape won't find.
- **URIs:** a Bluetooth adapter's URI (`elm327://bt:<address>`) carries its
  address; Havne's own labels shorten it, but Settings and the logs keep it
  whole.
- **Screenshots:** check the Activity page and Live for a VIN, and strip a
  phone screenshot's metadata (EXIF names the phone's maker and model).
- **Recording folders** end with the vehicle's label, if you named one.

When in doubt, describe the data in the issue instead of attaching it.

## Licensing

By contributing, you agree your contribution is licensed under the project's
license (see [LICENSE](LICENSE)). Keep copyright headers consistent with the
existing files.
