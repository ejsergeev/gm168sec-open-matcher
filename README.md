# gm168-clean

An independent, open implementation of a fingerprint matcher, written in C11 and compatible with the
Goodix GM168SEC sensor. It takes the raw frames of the sensor, enrols a finger and tells whether a later
touch is the same finger.

Status: complete enough to be used in place of the engine behind `gm168-matchd`. The program
`gm168-matchd-engine-clean` speaks the same public stdio protocol (`Protocol.md`, described in the
driver's `matchd/README.md`): INIT, QUALITY, ENROLL_BEGIN, ENROLL_ADD, ENROLL_FINISH, IDENTIFY and PING.
A template travels on the wire as GMTPL text (see [Templates](#templates)). Accuracy has been measured on
the fingers of one person only: read [Accuracy](#accuracy--honest-version) before relying on it.

The code was written by the clean-room method: the developer worked only from written behavioural
specifications and from black-box runs of a reference program, never from vendor code, disassembly or
decompiled output. The process, the roles and the origin of every part are documented in
[PROVENANCE.md](PROVENANCE.md). The design decisions taken along the way are logged in
[DECISIONS.md](DECISIONS.md). Comments in the sources cite the specification by chapter (`SPEC/…`,
`FORMATS`) and sometimes name the reference program (`gm168-oracle`, "the oracle"); neither is distributed.

## Sensor setup (and a note for those without Windows)

This project is only the matcher. Enrolling and verifying on real hardware also needs the libfprint
driver and the sensor's per-device key (`psk.bin`) in place. That key is normally recovered once on
Windows. If you do not have Windows, the separate project
[`mrcook1e-ai/goodix-gm168sec`](https://github.com/mrcook1e-ai/goodix-gm168sec) recovers the key on Linux
(read-only, for this exact sensor) and ships `.deb`, `.rpm` and Arch packages. It is a different codebase
with its own licence (LGPL-2.1-or-later) and is not part of this matcher.

## Trademarks and affiliation

Goodix and GM168SEC are designations of their respective owners. They are mentioned here only to state
what this software is compatible with. This project is not affiliated with Goodix and is not endorsed by
it. There is no Goodix code in this tree.

## Layout

| path | what |
|---|---|
| `include/gm168clean.h` | the library API |
| `src/pp.c` | P: preprocessing of a raw 80x64 frame, each frame on its own; quality and coverage |
| `src/feat.c` | F: feature extraction (planes, mask, anchor points) |
| `src/match*.c` | M: matching a probe against a template |
| `src/tpl*.c` | T: enrolment, overlap measures, duplicates, canonical form |
| `src/engine.c` | I: the protocol engine (requests in, replies out) |
| `src/feat_tables.c` | F: the tables T1–T4 computed from formulas; run at build time by `tools/gen-feat-tables.c` |
| `src/*_rules.c` | numeric thresholds of M and T from the behavioural specification (`spec-parameters`), kept in separate files |
| `src/veto.c`, `src/veto.h` | M: the veto layer, the places for this project's own refusal rules, and its one rule (R5) |
| `tools/` | command-line drivers, the generator of the tables of F, generators of synthetic data, the fit of the veto rule |
| `tests/` | test programs; `tests/synth/` holds the public synthetic tests |

## Build

Requires a C11 compiler and `make`; the library has no dependencies besides libc. The build first runs
a small program (`build/gen-feat-tables`, needs libm) that computes the tables of module F; when
cross-compiling, give the compiler of the build machine as `HOSTCC`.

    make            # builds into build/

| program | what it does |
|---|---|
| `gm168-matchd-engine-clean` | the engine |
| `gm168-pp`, `gm168-feat`, `gm168-match` | run one module on files |
| `gm168-session` | runs whole sessions: `enroll`, `mdump` |
| `gm168-accuracy` | measures accept rates over a sequence of recorded touches |
| the test programs | see [Tests](#tests) |

## Run

The engine reads requests on standard input and writes replies on standard output. It runs until
the input ends, or until a request declares a payload longer than 16 MiB. The relay `gm168-matchd`
starts the engine as a child process and talks to it over these pipes, so this program can be
started in place of the original engine. The driver's `replay-test.py` replays a recorded session
through it:

    ./replay-test.py build/gm168-matchd-engine-clean -- dark.bin enroll/ genuine/ impostor/

### Templates

The engine does not learn: IDENTIFY never returns an updated template, so a template stays as
enrolled.

ENROLL_FINISH answers the template as GMTPL 3 text. GMTPL 3 is GMTPL 2 with `scalar frozen`,
`scalar ring` and `scalar ring_size` after `scalar canonical`, and with the views always in their
own order. This engine writes `frozen` = the number of views, `ring` = 0 and `ring_size` = 0.
IDENTIFY accepts both GMTPL 2 and GMTPL 3 templates.

### Preprocessing

Module P processes every frame on its own. The only state of a P session is the dark frame given to
INIT: nothing learnt from earlier frames with a finger (gain maps, white reference, artefact background,
spot persistence, the previous output) is kept, so the result for a frame does not depend on which
frames came before it. A recorded touch gives the same image, quality and coverage in any session and
in any order.

`build/gm168-accuracy` measures, on any set of recordings, how many genuine and impostor touches
are accepted:

    build/gm168-accuracy --dark DARK.raw16 --enroll ENROLL_DIR --impostor IMPOSTOR_DIR s1=DIR s2=DIR

It enrols and tries the frames the way the open driver (`libfprint-goodix-gm168sec`) does, through the same
protocol calls:

- the frames of a directory are ordered by capture time and cut into touches where two frames are more than
  0.7 s apart (`--gap S`). The time is the file's modification time; copying files usually loses it, so
  `--times FILE` can give it instead (lines `PATH<TAB>SECONDS`);
- enrolment: QUALITY for every frame of a touch, and only the best usable frame (largest coverage, then
  quality) goes to ENROLL_ADD; a touch without a usable frame, or refused as a duplicate, is lost; at 12
  accepted touches, ENROLL_FINISH;
- verification: the frames of a touch go to IDENTIFY one after another, and the touch is accepted when one
  frame is.

The counts are given by frame and by touch. For impostors read the count by frame: every frame is an attempt.
`--enroll-all` is the former measurement, kept for comparison: every enrolment frame is offered to the
template, in name order, and every frame is a touch of its own. Such templates accept fewer impostors than the
ones a driver makes, so do not judge the engine by it.

#### Veto layer and its inputs

After its own acceptance steps the matcher passes through a veto layer (`src/veto.h`): five places
where a rule of this project may still refuse a comparison. The mode `own` (default) asks the layer and
`none` skips it; the engine takes `--veto own|none` or the environment
variable `GM168_VETO`, `gm168-accuracy` takes `--veto own,none` and measures each mode given.

The layer has one rule, R5, at the place `view_overlap`: a view of the template is refused when the evidence
for its alignment with the probe is too small,

    agree_ones + 3 * pairs_first + 2 * pairs < 484

Different fingers of one hand have ridges of similar flow, so an alignment with another finger can show
ridge agreement (agree_ones) nearly as good as a genuine one; what it lacks are point pairs. Neither
quantity separates the fingers alone, their sum does: a view with few pairs must have ridges that agree far
better than those of any other finger measured, and a view with ordinary ridges must have many pairs. Where
the matcher did not measure `ones` (its first check was already sure), `agree` stands in for it. The rule
replaced R4, a staircase of three clauses, one corner of which let an impostor through on the live sensor.
The other places are empty. How the weights and the threshold were chosen, the margin and the cross-checks
are in DECISIONS ("The veto layer", V-17 and V-18); `tools/veto-fit.py` chooses them again from
`--features` tables.

What the rule costs and what it gives is in [Accuracy](#accuracy--honest-version).

`gm168-accuracy --features FILE` writes what the layer is given, for building such rules. The file is
TSV with a header line, one row per call of each place, taken while the touches are measured in the
mode `none` (`--veto` must contain `none`; without `--veto` it is `none` alone):

| column | meaning |
|---|---|
| `set` | session NAME of a genuine frame; `enrol` for an impostor frame |
| `role` | `genuine` or `impostor` |
| `frame` | file name of the frame |
| `checkpoint` | 0 for an impostor frame; for a genuine frame the number of quarters of sessions before it (the template never changes) |
| `view` | number of the template view the call is about; for `frame_strong` the view of the best alignment, -1 if none |
| `point` | the place: `after_cascade`, `view_overlap`, `view_flags`, `view_changed`, `frame_strong` |
| 43 input columns | every input of every place, named as in `src/veto.h`, where each is defined; `-` where the place has no such input |
| `frame_score`, `frame_accepted` | score of the reply and 1/0 for the whole frame in the mode `none`; `-` if the engine refused the request |

Rows of one frame are in the order of the calls. A frame that M never compares (refused frame, no usable
alignment on any view) has no rows. The enrolment frames are not written. The table holds measurements of
fingerprints: treat it like the frames it was made from.

Each module can also be run on files. Raw frames are 10240 bytes: 80x64 u16, little endian.

    build/gm168-pp --dark DARK.raw16 --out DIR FRAME.raw16...
    build/gm168-session enroll --dark DARK.raw16 --target 12 --out T.gmtpl --dump DIR FRAME.raw16...
    build/gm168-session mdump --dark DARK.raw16 --template T.gmtpl --out DIR FRAME.raw16...

## Accuracy — honest version

All the numbers are for the present rule, R5, on templates enrolled the way a driver enrols them (see
[Preprocessing](#preprocessing)). All the fingers belong to one person: "impostor" means another finger of
that same person. Fingers of other people were not measured at all.

**The data the rule was chosen on** (measured by the developer). Eight fingers on two days, and two
recordings made on the live sensor (a ninth finger enrolled, touches of the other nine as impostors):

| | accepted |
|---|---|
| impostor (frame–template pairs), all sets | 0 of 35 326 (297 without the rule) |
| genuine frames, templates of day 1 | 488 of 670 (73 %; 577 without the rule) |
| genuine frames, templates of day 2 | 420 of 670 (63 %; 505 without the rule) |

The threshold was chosen on these very comparisons, so the zero says little by itself. The rule asks for an
evidence of 484; the highest of any impostor was 474. In the cross-checks the threshold was fitted without
one finger, one day or one set and tried on the part left out: no impostor passed, the closest by 6. When the
weights of the rule were fitted again as well, one of the 13 cross-checks let one impostor through. Details
are in DECISIONS (V-17, V-18).

**An independent check, offline.** The author of the specification replayed the work of the driver through the
engine's protocol, with a tool of their own (not `gm168-accuracy`), on ten fingers and three days. Templates:
nine fingers, each enrolled on each of the three days (27 templates).

| impostor frames | accepted (frame–template pairs) |
|---|---|
| single touches of the other fingers, all three days | 0 of about 37 000 |
| enrolment frames of the other fingers, several per touch | 0 of about 41 400 |

| genuine touches of day 3, one frame each | accepted |
|---|---|
| template of day 1 | 399 of 545 (73 %) |
| template of day 2 | 390 of 545 (72 %) |
| template of day 3 (the same day) | 453 of 545 (83 %) |

The third day was not in the data the rule was chosen on; days 1 and 2 of eight of the fingers were, so the
impostor counts are only partly on new data.

**On the live sensor,** through fprintd with this engine, a right index finger enrolled by it, in a session the
choice of the rule never saw:

| | accepted |
|---|---|
| touches of other fingers | 0 of 150 (451 frames) |
| touches of the enrolled finger | 30 of 30 |

The templates of three live enrolments, tried against the impostor touches of all three live recordings, accept
0 of about 4 200 frames; without the rule they accept from 0.5 to 3 % of such frames. Two of these three
recordings were used to choose the rule.

**Weak spots.** Ring fingers and little fingers. With the template of day 1, genuine accepts by finger range
from 23 of 61 to 60 of 60. Expect to touch the sensor again, or enrol another finger.

**What went wrong before.** The previous rule, R4, was chosen and checked on templates that were not enrolled
the way a driver does it. Those measurements showed no impostor accepted, but on the live sensor R4 accepted 2
of 280 touches of other fingers. The way of measuring was then corrected and the rule chosen again; the result
is R5.

**What the zeros mean.** By the rule of three, 0 of about 80 000 (both offline counts together) would bound the
impostor accept rate at about 0.004 % with 95 % confidence *if* the comparisons were independent. They are
not: there is one person, and the same frames are tried against many templates. These numbers are
indicative; they are not a guarantee.

To measure your own recordings, use `gm168-accuracy` (see [Preprocessing](#preprocessing)).

## Tests

    make check

This is the public test suite and contains no biometric data. `tests/synth/synthgen.c` generates
the input:

- a synthetic dark frame;
- synthetic touches of four synthetic fingers;
- a few defective frames.

The generator uses integer arithmetic only, from a fixed seed, so it produces the same bytes on
every platform. `tests/synth/run.sh` then runs every module on these frames:

| module | what runs |
|---|---|
| P | preprocessing of every frame |
| F | feature extraction in both modes |
| T | enrolments, with duplicates, poor frames and a reached target |
| M | each template against its own and the other fingers' touches |
| I | protocol scenarios in `tests/synth/I-off/`: enrolment, verification, several candidates, refusals 1–6 |

The test compares the sha256 of every output file with the expected list
`tests/synth/expected.sha256`. The expected values were produced by this implementation. After an
intended change in behaviour, `make check-record` rewrites them.

`make check` also checks that P does not depend on the order of the frames: the frames in three
orders, and each frame alone, give the same outputs (`tests/synth/pp_order.sh`).

`make check` also runs the M and I cases in the mode `none` of the veto layer, which must give the bytes
of `tests/synth/expected-none.sha256` (the M and I outputs without the rules of the layer), counts the
files where the mode `own` differs, and checks the shape of a `--features` table and the driver-like enrolment of `gm168-accuracy` (`tests/synth/veto.sh`).
`tests/test_veto.c` checks the rule itself on hand-written quantities at and around its thresholds.

`make check` also rebuilds the tables of module F from their formulas, compares them with the ones
compiled into the library and checks their sha256 against `tests/feat_tables.sha256`
(`tests/feat_tables.sh`).

`make check` is self-contained: it needs nothing that is not in this tree.

    make test VECTORS_ROOT=/path/to/vectors/dev

**You cannot run this one from the public tree.** It checks the code against the clean-room acceptance
vectors, and neither the vectors nor the specification they belong to are distributed: the vectors contain
recorded sessions, which are biometric data. The target is kept to show how the code was accepted. It
runs the vectors of P, F, M and the enrolment cases of T. P is compared with the references in which every
frame is processed on its own (`fresh/`). The M vectors come from the reference program with its own
refusal rules, which this tree does not have, so M cases where such a rule fired differ; so do cases where
the reference skips the remaining views of a linked group after a strong verdict (DECISIONS M-7). Each module's
directory can also be set separately with `VECTORS`, `VECTORS_F`, `VECTORS_M` and `VECTORS_T`.

## License

GNU Lesser General Public License, version 2.1 or (at your option) any later version. See
[LICENSE](LICENSE).
