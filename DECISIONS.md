<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->
# DECISIONS — non-obvious choices and their basis

This is a log: entries were written when each decision was taken and are not rewritten
afterwards, apart from notes on what became of them.
- Some entries describe parts that have since been removed or replaced (learning, adaptation between
  frames, earlier veto modes and rules, comparison tools). They carry a note saying so.
- "The oracle", "the reference" and "the reference program" are the reference implementation against
  which behaviour was checked: a black box, compared by its inputs and outputs (the "vectors").
- "SPEC/…", "P.md", "F.md", "M.md", "T.md", "I.md" and "FORMATS" are chapters of the behavioural
  specification this code was written from. "A" is its author, "A-…" are the author's written answers and
  assignments, "Q-…" are questions to A, "S1" to "S8f" are stages of the work.
- The reference, the vectors, the specification and the exchange with A are not distributed with this
  tree. How they relate to the code is described in PROVENANCE.md.

Source: SPEC/P.md v2 (2026-12-11), dev vectors `vectors/dev/P`, and oracle runs on our own synthetic
sessions (`tools/synth-session.py`, seeds 1–48, 25 frames each, session and fresh modes).

## Module P

### D-1. Readings of the spec where the text allows more than one choice (match all dev vectors)
- П3.7: the intermediate `(G1·P0 + 4096) >> 13` is not truncated to 16 bits before it is multiplied by G2;
  products are signed 32-bit with wrap-around, then an arithmetic shift.
- П3.8: the G1 smoothing uses σ = 3276800 ÷ n with n already incremented.
- 8.4: each smoothing pass reads the previous pass's Q (copy, not in place); Cs(i) is the raw 21-bin sum
  (without +10); Cs is 0 outside 10..389. Otsu with Nt = 0 takes cell 0. K = 1 (two-peak test) can still
  be overridden by K = 2 from the peak search.
- 8.3 mean: i·h(i) is an unsigned 32-bit product with wrap-around.
- 8.7: Acc is a signed 16-bit sum; the walk adds the magnitude of the pixel it is on, then steps
  (checked against the alternatives "magnitude of p every step", "step then add", 5/7 steps, and stop
  when the condition fails: all worse against the oracle).
- §3.17: the BFS queue is linear: at most 2450 pushes per component; pixels beyond that are labelled but
  not expanded. **Not exercised** by dev or synthetic vectors.
- П7: the "suspicious" rerun of П3 is a full П3 with n = 5 (see D-2).

### D-2. The П7 rerun of П3 also updates G1 — confirmed (A-001 p.1, P.md v3 П7.6, §6.2); removed in S8p1 (P-S2)
Found by experiment (synthetic s33/005, s18/014), then written into the v3 text.

### D-3. П10.2 is skipped after any П7 "suspicious" verdict — confirmed (A-001 p.2, P.md v3 П10.2)
Found by experiment (s44/000 label bits). Of the two equivalent-on-our-data variants, A confirmed
"skip if П7 said suspicious" (the one we had chosen), not "skip if П7 code ≠ 0".

### D-4. 8.9 relabels all pixels of the chosen components — withdrawn (A-001 p.3)
The v2 text (only Lb = 0 pixels) was right. Our mismatch on s19/002 and s38/003 came from the 8.5 index
error (D-5). Reverted; both frames still match after the D-5 fix.

### D-5. "> 50 strong pixels" boundary of 8.7 — resolved (A-001 p.4, P.md v3 8.5, 8.7, §3.16)
v2 shifted the 8.5 statistics by one percentile. Correct: S5 = q_4, S6 = mean[q_2, q_6], S7 = q_8,
S8 = q_7, where pct_j is the (j + 1)·10 % percentile. In the upper pass, an Acc > vB pixel with G1a > vBig
also counts as strong. All control values of A-001 for s16/000 and s16/002 match exactly.

### D-6. Q-002 points — resolved (A-002, P.md v4); nb > 20 and Td = 56 removed in S8p1 (P-S2)
- nb > 20: the analysis is now described (8.9а, §3.18); 8.7 grows a region instead of ERR_UNSUPPORTED.
  A-002 control values on s43/020..023 (|Mb|, Tb, Lb = 3 from 8.9а, rc) all match.
- П7 with S = 1 works on DS(AUX) from step 1. A-002 control values on s210/027 match.
- П7 threshold Td = 56 when n ≥ 100 (found by A). Verified on our own alternating sessions (n up to 130):
  with Td from v4, 750/750 rows match; with Td fixed at 64, 10 rows differ.
- ERR_UNSUPPORTED is gone from the code: oracle v1.2 never produces it.

### D-7. 8.9а over-labelling in long sessions — resolved (A-003, P.md v5 8.2); removed in S8p1 (P-S2)
Cause: in v4 the coverage condition of 8.2 seemed to gate only Tc; it gates the whole background-model
update (Tc, av, Bm, nb, Cnt). Our earlier experiments ("skip 8.9а when coverage < Tc", Mb threshold Tc·nb)
were near misses and are not used. All A-003 control values match (s106/024, s228/021, s302/110).

### D-8. fg in 8.2 is the number of MASK pixels (P.md v5), not the П2 fg; removed in S8p1 (P-S2)
П2 fg counts a pixel twice when it is both below Tfg and saturated (§7 p.1). The v5 text defines fg in 8.2
as the MASK pixel count; we follow it. All our data gives the same result with either definition
(8640/8640 rows each), so the vectors do not pin this down. The rest of П8 (8.9 cv, 8.11) keeps the П2 fg
as before.

## Module F (F.md v1)

### F-1. Readings where F.md leaves the width of an intermediate open
F.md says intermediates are signed 32-bit unless stated otherwise. In five places that rule
would make a value meaningless, so a reading had to be chosen. Checked on vectors/dev/F
(2900 .feat files) by building each alternative:
- 6.4: at most 5 evaluations (refine, then step); 6 evaluations: 2402/2900. Pinned.
- 6.6: σ = (EXP2(..)·78643) >> 16 in 64-bit; u32 wrap: 2888/2900. Pinned.
- 6.8.1: a1 = (C·k) >> 25, a2 = (S·k) >> 25 in 64-bit; 32-bit wrap: 55/2900. Pinned.
- 6.5: (l − r)·512 in the angle interpolation in 64-bit. Not pinned: it never exceeds 32 bits on
  dev, on 20,800 synthetic files, or on 672 extreme-contrast images (counter = 0).
- 6.8.7: (d_k − μ_c)² >> 16 in 64-bit. Not pinned: never exceeds 32 bits, same data.
The two unpinned points are left as the natural reading; they cannot change any output
that has been observed.

### F-2. Branches the vectors do not reach
Dn = 0 in 6.5 (division by zero), det = 0 is reached and gives zero offsets as stated.
i16 truncation of v in 6.3 and |y| = 2^31 in ATAN2 never occur (F.md §7.2 says the same).
Our code does not divide by zero there: Dn = 0 gives a = i16(k·512). This is not a statement
about the device.

### F-3. Tables T1–T4 are computed from formulas (S8b; F-tables.md v2, A-S8b) — new edition
Until S8b the four tables were copied as numbers from F-tables.md v1 and carried the `vendor-table`
marker. F-tables.md v2 gives them as formulas, so the numbers are gone from the sources. What is written
in `src/feat_tables.c` is only what the chapter lists: 13 pairs (length, σ) for T1 and its two
corrections (centre of L8 +1; the two neighbours of the centre of A0 +1), A and σ of ω with its three
exceptions for T3, the angle rule for T2 and the neighbour rule Λ for T4.

- **Built at build time, not at run time.** `src/feat_tables.c` (`gm_feat_tables_build`) is compiled
  into the small program `tools/gen-feat-tables.c`, which the Makefile runs once; its output
  `build/feat_tables_gen.c` (not in the repository) is compiled into the library as the same constant
  arrays `GM_T1_*`, `GM_T2`, `GM_T3`, `GM_T4` as before. Reasons: the working algorithm keeps having no
  floating point at all (F-tables.md v2, P.md §3.12) and the engine does not link libm; the tables stay
  `const`, so there is no initialisation order and nothing to guard between threads; the result depends
  on the libm of the build machine only, once, and `make check` verifies it. Cost: the build runs a
  program on the build machine — when cross-compiling set `HOSTCC` (and `HOSTCFLAGS`).
- **Determinism.** Only `floor`, `exp`, `cos`, `sin` in double; π is a decimal constant. Every
  operation is its own statement on a double variable. The distance of every computed value to the
  nearest point where the table entry would change is at least 1.0e-3 (T1, in units of one tap),
  3.6e-2 (T2) and 1.7e-3 (T3) — about 10^12 units in the last place, so neither the rounding mode, nor
  contraction to fused multiply-add, nor a libm whose `exp` is off by a few ulp can change an entry.
  `gen-feat-tables --margins` prints these distances. The three exceptions of T3 are not part of that
  minimum: their entries are set, not computed.
- **Reading of the text.** T1: Σ is summed over the taps in the order k = −a..a. T3: index 0 is not
  defined by the chapter (D = 1..255) and never read (Ф14 skips D ≤ 0); it is 0 as before. T4, k = 2:
  the corner "between" two adjacent sides is found as the corner common to both; k = 3: "corners at a
  side" are the two corners adjacent to that side.
- **Check.** `tests/test_feat_tables.c` rebuilds the tables with the flags of the current build,
  compares them with the compiled-in arrays and writes these in a fixed byte layout;
  `tests/feat_tables.sh` compares their sha256 with `tests/feat_tables.sha256`. No table value is
  written in the tests. Before the v1 numbers were deleted, the built tables were compared with them
  once: 0 differences in all four tables (S8b report).
- The kernels Г5(1,0) and Я3 used by F belong to P.md §3.12 and stay as they are in `src/feat.c`; they
  are not part of T1–T4. The formula of T1 with n = 5, σ = 1 gives the same five numbers (checked once).

The tables of M and T (M-4, T-3) are not touched by S8b and keep their marker (renamed in S8d, S8d-1).

### F-4. Verification state across enrolment frames (S5, F.md §6.2, I.md §7)
Until S4 an enrolment-mode extraction zeroed the stored verification state (pos, dens, neg, coh). F.md
§6.2 says an enrolment frame *starts from* a zero feature, while the state is reset only by I after a
match and at process start; I.md §7 lists IDENTIFY step 4 as the only writer of Пр*. Since S5 an
enrolment frame runs with a zero verification state and the stored one is put back afterwards. F vectors
never mix modes in one session, so dev F is unchanged (2900/2900). Neither reading changes any reply or
template on dev I or on the oracle cross-check of the S5 report (the probes differ only in pos/neg);
the code follows the text.

### F-5. Ф8 voting map for M (S5, M.md §6.7.1)
gm_feature carries the class map of Ф8 step 3 as VM (255 plus, 128 neutral, 0 minus; all 0 when Ф8 stops
at step 1). It is not part of GMFEAT; the engine passes it to M as the probe plane `vote`.

## Module M (M.md v1)

### M-1. МК outside the image (M.md §6.7.4.1, §7.2.1)
As prescribed: the missing row 64 and column 80 are zero vectors, so СХ is false and that pass
stops at its first comparison. Nothing is read or written outside the maps.

### M-2. Branches the vectors do not reach
Measured with gcov on dev/M plus 73,290 extra oracle cases (see the S3 report).
- Unreachable in this product: ВЕТО0 branches that need hdr0 ≥ 2 and the hdr0 > 0 rule
  (no side header, so hdr0 = 0, §1.2); the pb ≥ 5 ∧ hdr0 ≥ 3 block; cls2 = 2 (needs hdr0 > 2), so the first В6 rule
  `cls2 > 1 …` never fires.
- Not observable through vectors: КЭШ with filled spare cells (the similarity refusal, СОГЛ
  mode 0, the age-19 roll-over). On M input all cells are empty (§8), and GMTPL carries no cells.
- Reachable but never hit: the ОТБОР case where a candidate replaces one entry and then drops a
  second one inside the same radius; the "tight" variant of the В3 block test (needs qP < 40
  with rel, o3 > 210 on a view with L > 0).
These are written as the text says and are checked by reading only.

### M-3. Spec constants that the data does not pin
Changing these single constants left all 1709 dev results unchanged: the r3 < 15 penalty in ПЛ,
the 946 limit on decided triplets in ТРОЙКИ, the r2 > 195 choice in СОГЛ and c_rej > 6 in В1-E.
They follow the text. No point of M needed a choice between readings: M.md fixes the widths and
the rounding everywhere the code depends on them.

### M-4. Threshold rows of M (spec-parameters)
The threshold rows embedded in M.md (ПА, ПБ, ОЦ1–ОЦ3, ТП1–ТП3) are kept only in src/match_rules.c,
marked `spec-parameters`. Decision taken at stage S8: the threshold rows stay, as functional parameters
needed for the decisions to agree with the behaviour of the device; the product's rule programs and
tables were removed from the tree (S8a to S8c0), and the veto layer is this project's own (S8c). Since S8c0
the tree holds no rule list of the chapter that refuses a comparison: see "The veto layer" below.

### M-5. ОБН-Ш key — resolved (A-S3-holdout, M.md v2, FORMATS §7.1)
M.md v1 used the view number k as the third key of ОБН-Ш. The holdout found one probe where this
gives a different `order`. M.md v2 replaces k with the stored view field `seq` (may repeat) and fixes
the procedure: selection with exchange, taking the first strictly better view. Implemented as
written, `seq` is read from GMTPL. The earlier insertion sort gave the same result on dev only
because there seq = k for freshly enrolled templates or no two keys tied.

Since S8a the tree has no ОБН-Ш: M keeps `order` (S8-3).

### M-6. M.md v3: learn = 1 (СЗЯ) and GMTPL 2
КЭШ is gated on learn = 0, as before. After ЗАП, a score < 1 at learn = 1 is replaced by СЗЯ, which returns
0: the comparison with non-empty spare cells is outside the specification (§3.7), and on M input the cells
are always empty. The GMTPL reader takes version 2 (`learn_count`, `canonical`, link flag F) and still
accepts version 1. M ignores the flags, as §1.2 says.

### M-7. The views of a linked group are all compared (S8d, A-S8d p. 7)
M.md §3.3 skips the remaining views of the linked group once a view of the group was accepted and a view
was judged strong. This tree compares them all, a deliberate departure from the chapter. The other
condition of the same step, a template at its full capacity, stays: no template measured is that large.

It cannot change whether a touch is accepted. The skip only starts after a view was accepted, and from
then on the score is a mean over accepted alignments of at least 5 pairs each, so it is above 0 with or
without the further views. What changes is the score itself, the record of the views and the time.

Measured on the eight fingers, templates of day 1 and of day 2 (670 genuine and 4690 impostor
comparisons each), `own` and `none`: every one of the 10 720 answers per mode is the same.

| templates | mode | genuine accepted | impostor accepted |
|---|---|---|---|
| day 1 | `own` | 514, was 514 | 0, was 0 |
| day 1 | `none` | 582, was 582 | 32, was 32 |
| day 2 | `own` | 432, was 432 | 0, was 0 |
| day 2 | `none` | 503, was 503 | 24, was 24 |

The impostor views that reach acceptance are as many as before (57) and the closest ones to passing R4
have the same quantities, so the margins of V-14 to V-16 stand. Genuine touches show more accepting
views (3147, was 1634), so later work on rules sees more of the data. The score moves in 475 genuine
answers (`own`), by -39 to +47, 0.3 on average. Processor time per touch, P and F included: genuine 28 ms,
was 25; impostor 27 ms, unchanged.

Both expected lists of the synthetic tests were recorded again (`expected.sha256`,
`expected-none.sha256`).

## Module T (T.md v1)

### T-1. Working fields are not modelled
КЭШ inside ЗАМЕНА (§4.3 step 7) and the age reset at learn 0 → 1 (§4.1 step 3) change only the spare
cells. They are not part of the state (§1.1), КАНОН empties them, and at nu = 0 the stored template stays Ш0
(§1.3). So no КЭШ call is made from T: no output can depend on it (§6 p. 11).

Since S8a the tree has no learning (§4), so this entry describes code that is gone (S8-1).

### T-2. Unreachable branches written as allowed
ЗАМЫК with s > v (§6 p. 5) writes nothing. СЗЯ, ПЕРЕГР at ref = −1 and the ЗАМЫК of a 50-view enrolment
follow the text; T.md §7 says the vectors do not cover the last two (see the S4 report for what the
oracle cross-check reached).

Since S8a ПЕРЕГР is gone with the learning that called it; ЗАМЫК has no extra vertex (S8-1).

### T-3. Thresholds of T (spec-parameters)
The acceptance rules of РЕГ-З (§2.4 step 6) and РЕГ-О (§4.5 step 6) live only in src/tpl_rules.c, marked
`spec-parameters`. Decision taken at stage S8: they stay, as functional parameters, on the grounds given
in M-4.

Since S8a nothing calls `gm_t_rule_rego` (РЕГ-О belongs to learning). The file was left as it is: A-S8a
says not to touch the files of thresholds.

## Module I (I.md v1)

### I-1. Data path from F to M and T
The engine turns F's output into the probe and the enrolment sample through the same GMFEAT text reader
as the M and T vectors (FORMATS §7.2), then adds `img`, `vote` and `history`. This keeps one definition of
"probe as M reads it" for the vectors and the engine. Each candidate gets a fresh copy of Пр (I.md §5.1:
only the matching call changes Пр, and the loop ends there).

### I-2. Template on the wire
Only the conditions of I.md §6 are checked: the bytes start with `GMTPL 2`, contain no NUL, parse, and
serialise back to themselves; then the canonical-state checks of §6 p. 2. One more condition, allowed by §6 ("states
the engine could not produce"): ref = −1 with a view of group 1 is rejected. T assigns group 1 only together
with a reference view (ОПОРА, ПЕРЕГР §5.4) and ЗАМЫК only spreads an existing group, while M's ЛИНК (§3.5)
and МОЗ read Λ(ref, k) for group views; a fuzzed record of this kind made M index Λ(−1, k). Records longer
than 2 MiB are rejected (5): a full template is about 1.2 MB. Every record is checked before F runs (§5 step 3), and parsed
again from the request for its M call.

### I-3. Reply payloads
Statuses 1, 2 and 5 carry no payload. Status 3 carries a payload only on ENROLL_ADD after step 3 (8 bytes)
and on INIT (a short ASCII text); I.md §1.1. The version string V is "gm168-clean engine 0.5 (I.md v1)".

### I-4. Behaviours not pinned on dev I
Dropping the reset of Пр* after a match (§5 step 8), passing VM ≡ 0, and wiping the verification state on
enrolment frames all give 47/47 on dev I. The oracle cross-check (random scenarios, S5 report) pins VM;
the other two never change a reply or a template there either (see F-4). The code follows the text.

## Publication (S7)

### S7-1. Public tests on synthetic data
`tests/synth/synthgen.c` generates every input of `make check` from one fixed seed:
- a dark frame and a dark frame P0 refuses;
- four synthetic fingers: phase fields with singularities, 22 enrolment and 10 verification touches
  each;
- defective frames.

It uses integer arithmetic only (splitmix64 and CORDIC with literal constants), so the bytes do not
depend on the platform's libm. The expected outputs are this implementation's own: sha256 of every
output file, in `tests/synth/expected.sha256`. The protocol scenarios `tests/synth/I-off/*/script` were
written once by `tools/synth-scripts.py` against this engine and are kept as text.
`test_engine` with RECORD=1 records the engine's answers in the FORMATS §11 layout.

### S7-2. `gm168-session`: whole-session runs with the oracle's command lines
`enroll` follows the caller's rules of I.md §4 and the dump layout of T.md §7. `mdump` follows M.md §8:
- every frame is one call of M, whatever P returned and whether usable or not;
- the template is fresh for each frame, and s_in = 0;
- history Н carries across frames, and Пр* is reset after a match.

On the dev vectors, `enroll` reproduces T/sess*/enroll-* (880 files and 4 reports) and `mdump`
reproduces M/sess1, M/sess2 (2880 files) byte for byte. That the oracle also goes on with a frame of
rc 10666 or 30001 was seen on synthetic frames, which the dev vectors do not contain (S7 report).

## The veto layer (S8c0, A-S8c0; rules S8c, A-S8c, A-S8c2, A-S8c3, A-S8c4, A-S8e; 2026-12-22, 2026-12-23)

This section replaces the earlier one on the veto modes `full`, `no-pr` and `no-veto` (V-1 to V-3 of
S7d); the git history keeps it.

### V-1. What was removed
M.md ends several of its steps with long lists of rules that refuse a comparison the earlier steps would
accept. They were the product's rules, and they are gone from the tree:
- `src/match_tables.c` and `src/match_tables.h` (the two generated rule lists of the cascade),
  the script in `tools/` that generated them, `tools/veto-compare.py`;
- from `src/match_rules.c`: the rule blocks of the overlap check, the rules on the two verdicts of a
  view, the rules for a view that has changed, the rules of the last step of the final check;
- their private input structures and the modes `full` and `no-pr`.

What stays is what the former mode `no-veto` kept, unchanged: the threshold rows (M-4), ПРЕД, ОЦ with its
strict output, the strict rule of §3.3 step 15, ВЕТО0, step 3 of the overlap check (strong := 0 at a
very large overlap) and steps 1–5 of the final check. `src/tpl_rules.c` is untouched.

The marker of threshold files (`vendor-table` then, `spec-parameters` since S8d) is now only in
`src/match_rules.c`/`.h` (threshold rows of M) and `src/tpl_rules.c`/`.h`.

### V-2. The layer and its places
`src/veto.h` and `src/veto.c` hold this project's own layer. Since S8c it has one rule, at
`view_overlap` (now R5, V-17; before it R4, V-15, R3, V-12, R2, V-9, and R1, V-6); the other places let the comparison through. `src/match.c` calls a place exactly where a removed list was called, with the
quantities that list was given. The names are this project's, by the meaning of each quantity; veto.h
defines every one.

| place | where in M | may do | inputs |
|---|---|---|---|
| `after_cascade` | end of the acceptance cascade of a view | lower strong, weak | fit; strong, weak |
| `view_overlap` | overlap check of a view, before its step 3 | refuse the view (it is then counted in views_refused) | fit; area_x100, level, caller_level, views_refused |
| `view_flags` | right after the overlap check | lower strong, weak | fit; strong, weak, probe_level, caller_level, ratio |
| `view_changed` | a view not in its initial state, once it counts as agreeing | refuse the view | fit; vote_pct |
| `frame_strong` | after the loop over the views, last step of the final check | take the strong accept away | strict_class, quality_gap, new_area, vote_class, vote_pct, strong_on_base, caller_extra, points_lost_pct, points_outside, points_margin, best_ones, best_agree, best_pairs_first, best_pair_pct |

"fit" is the 21 quantities of one alignment (`gm_veto_fit`). It is the union of what the removed lists
read, so each place gets at least what its list got. `after_cascade` stands for both generated lists:
they had the same inputs and were called one after the other.

Choices:
- `caller_level`, `caller_extra` and `ratio` are always 0 in this engine (M-2). They are passed on because
  the task says each place gets the same quantities.
- `frame_strong` also gets the number of the view of the best alignment. M did not keep it; it is now
  remembered next to the best record and used for nothing else.
- With no learning every view stays in its initial state, so `view_changed` is not reached from the
  engine. The place is kept because a rule list stood there.

### V-3. Modes
`own` (default) asks the layer; `none` returns from each place before any rule. Until S8c the layer was
empty and both gave the same bytes; `none` still gives those bytes (V-4). The engine program takes `--veto own|none` (also `--veto=MODE`), else
`GM168_VETO`; `gm168-session` and `test_engine` read `GM168_VETO`; the library calls are
`gm_engine_set_veto` and, in M, the process-wide `gm_match_set_veto`. An unknown name, the old names
included, exits with code 2.

V of INIT no longer names the mode: it is "gm168-clean engine 0.8 (I.md v1, learning off)" in both. This
is the one place where the bytes differ from S8b run with `--veto no-veto`, whose V ended in
", veto no-veto)".

### V-4. Behaviour
Every output of the tree, in both modes, equals the output of S8b in its mode `no-veto`. Against the
former default (`full`) it differs wherever a removed rule fired: 51 of the 222 M files and 4 of the 19 I
files of the synthetic tests. `tests/synth/expected.sha256` was recorded again once (S8c0 report).
The M vectors of the clean-room acceptance were made by the reference with its rules, so `make
test-match` is expected to differ on the cases where a rule fired. No vectors were given for this
stage, so this was not measured.

S8c: the mode `none` is unchanged. Its M and I outputs are kept as `tests/synth/expected-none.sha256`
(the 241 M and I lines of the expected list of S8c0) and `veto.sh` checks them. The mode `own` changes
64 of these 241 files (60 M, 4 I); `tests/synth/expected.sha256` was recorded again once for it. On the
synthetic touches `own` accepts 28 genuine M cases where `none` accepts 41 (of 44), and 0 of the 60
impostor ones (`none`: 1); the synthetic fingers are not real ones, so this says nothing about accuracy.
S8c2 (rule R2 instead of R1): `none` is still unchanged; `own` changes 53 of the 241 files (49 M, 4 I),
and `expected.sha256` was recorded again once. `own` accepts 35 of the 44 genuine M cases and 0 of the
60 impostor ones. S8c3 (rule R3): `none` unchanged; `own` changes 52 of the 241 files, `expected.sha256`
recorded again once; `own` accepts 34 of the 44 genuine M cases and 0 of the 60 impostor ones.

### V-5. Trace and `gm168-accuracy --features`
`gm_veto_set_trace` reports every call of every place with its inputs by name, in either mode, before
the place decides. `gm168-accuracy --features FILE` writes them as TSV with the result of the touch in
the mode `none` (format in README). The rows are collected only while the tool runs the mode `none`,
so the result on a row is never one that a rule of the layer has changed.

`tests/synth/veto.sh` (part of `make check`) runs the M and I cases again in `none` and, until S8c,
compared the
bytes with `own`, and checks the shape of a `--features` table made from synthetic touches.


### V-6. Rule R1, "few pairs" (S8c) — superseded by R2, V-9
At `view_overlap`, in the mode `own`, a view is refused when

    pairs_first <= 14 and pair_pct <= 33

Why an impostor alignment looks like this: two different fingers of one person have ridges of similar
width and flow, so an alignment that lays one over the other can find the ridge planes agreeing over a
large common area (score and agree as high as for a genuine pair), but the points of the two fingers
are not the same points, and only a few pair by chance. So the pairs stay few in number (pairs_first)
and a small part of the probe points that could pair (pair_pct). A genuine alignment with as few pairs
is usually one where the probe and the view barely overlap; such a view is lost, and the touch is still
accepted when another view of the template agrees.

The rule is monotone in both quantities: fewer pairs or a smaller share never turns a refusal into a
pass. It is a conjunction, so a genuine view with few pairs but a large share (small overlap, well
paired) or many pairs but a small share (large probe) passes.

Why `view_overlap`: a refused view is skipped as a whole, as the overlap check does, and is counted in
`views_refused`. Lowering strong and weak at `view_flags` would leave the view in the agreement count
and the vote map that the fallback at the end of M reads. On the data of V-7 both gave the same counts
(389 genuine, 0 impostor), so the choice rests on that reasoning, not on a measurement. The other three
places stay empty: no rule on their quantities was needed. The interface of the layer did not change.

### V-7. How the thresholds were chosen (S8c)
Data: the frames given for S8c, six fingers of one person on two days. Template: `gm168-accuracy
--enroll` on the enrolment frames of day 1 (dark frame of day 1, target 12). Genuine: the touches of that
finger on both days; impostor: the touches of the other five fingers on both days. One frame per touch.
`gm168-accuracy --features`, one table per finger, gave the inputs of the layer in the mode `none`.
`none` accepts 446 of 504 genuine touches and 17 of the 2520 impostor comparisons (504 touches × 5 other
templates).

`tools/veto-fit.py` reads these tables and nothing else. Its unit is an accepting view: a `view_flags`
row with weak = 1. Every accepted touch, genuine or impostor, had one; each of the 17 impostors had
exactly one. A rule's threshold on a quantity is the most extreme value of that quantity among the 17
impostor views, moved outward by a margin of ceil(0.25 · IQR), the interquartile range of the quantity
over the 678 accepting views of genuine touches: 3 for pairs_first (IQR 10), 7 for pair_pct (IQR 25).
The script estimates the genuine touches kept as those with at least one accepting view not refused;
the estimate (383) is close to the engine (389), which can still accept on views after a refused one.

The pair of quantities: the script's free search (`--search`) over every pair of pairs_first, pairs,
score, agree, near_pct, pair_pct, total and cover picks pairs_first and pair_pct with these margins.
Also tried and not taken:
- a third quantity, agree <= 216: 408 genuine on the engine, but in the cross-check with the left index
  finger left out one impostor passes (its agree is above that of every other impostor);
- two rules of two quantities each from the free search (`--search --rules 2`): 419 genuine
  estimated, but the rules it picks change from fold to fold and in three of the eight folds of V-8
  impostors pass (3, 3 and 2);
- margins of 0.5 · IQR (pairs_first <= 16, pair_pct <= 39): 347 genuine, barely above the earlier layer.

### V-8. Margins and cross-checks (S8c)
Margins, measured on the engine by moving one threshold at a time (`own`, all 3024 comparisons):

| thresholds | genuine | impostor |
|---|---|---|
| 14, 33 (chosen) | 389 | 0 |
| 11, 26 (no margin) | 419 | 0 |
| 10, 26 | 423 | 2 |
| 11, 25 | 422 | 1 |
| 14, 25 | 417 | 1 |
| 10, 33 | 412 | 2 |

The impostor views nearest to the rule have pairs_first = 11 and pair_pct = 26; the chosen thresholds
lie 3 pairs and 7 points of per cent beyond them. 110 and 94 accepting genuine views lie in these margins.
The margins cost 30 genuine touches (419 → 389).

Cross-checks: the script fits the thresholds again without part of the data and counts on that part,
and the engine was run with each fold's thresholds. A finger left out is neither a template nor an
impostor in the fit; a day fitted alone sees only the touches of that day.

| fit without | thresholds | genuine kept (engine) | impostors passing (engine) |
|---|---|---|---|
| left index | 14, 32 | 80 of 80 | 0 of 824 (none: 5) |
| left little | 14, 32 | 75 of 78 | 0 of 848 (none: 4) |
| left middle | 13, 32 | 53 of 68 | 0 of 848 (none: 10) |
| right middle | 12, 32 | 62 of 76 | 0 of 836 (none: 8) |
| right ring | 14, 33 | 48 of 67 | 0 of 852 (none: 5) |
| right thumb | 14, 32 | 77 of 77 | 0 of 832 (none: 2) |
| day 2 (fit on day 1) | 14, 32 | 194 of 221 | 0 of 1235 (none: 8) |
| day 1 (fit on day 2) | 14, 27 | 209 of 225 | 0 of 1285 (none: 9) |

"Genuine kept" is out of those `none` accepts. No fold lets an impostor through; the thresholds move by
at most 2 pairs and 6 points from the full fit. Limits: all fingers belong to one person, the impostor
comparisons are not independent (30 ordered pairs of fingers), and the 17 impostor views that fix the
thresholds come from 5 of the 6 templates. One impostor frame whose own finger never produced a
row cannot be attributed to its finger by the script and stays in the fit of every finger fold.

### V-9. Rule R2, "few pairs, ordinary ridges" (S8c2; replaces R1) — superseded by R3, V-12, as its clause b
At `view_overlap`, in the mode `own`, a view is refused when

    pairs_first <= 15 and agree_ones <= 424

agree_ones is agree + ones: the agreement of the two ridge planes over the common area (each 0..256).

Why R1 was replaced. R1 (V-6) refused a view with pairs_first <= 14 and pair_pct <= 33. A checked it on
all ten fingers of days 1 and 2, four of which the fit never saw: 5 impostor comparisons out of the 56
that `none` accepts still passed, each with a finger the fit had not seen. All
five had very few pairs (pairs_first 5 to 9) and a share of pairs from 34 to 85 %. pair_pct is pairs
divided by the probe points inside the view's window; when the common area is small, only a handful
of points fall into it, and two or three chance pairs make a large share. The conjunction let these
views through on the very quantity that has no meaning at such small numbers.

R2 keeps the count of pairs and replaces the share by the agreement of the ridges. Both are measured
on the common area as a whole (cells, not points), so neither turns large by chance when the area or
the number of points is small. Why an impostor alignment looks like this: different fingers of one
hand have ridges of similar width and flow, so the ridge planes agree fairly well, but no better than
that; what such an alignment lacks are point pairs. A genuine view with few pairs is kept only when its
ridges agree clearly better than any impostor alignment measured. The rule is monotone: fewer pairs or
lower agreement never turns a refusal into a pass. pair_pct and near_pct are no longer used.

Check before fitting on them: the rule fitted on the data of S8c alone (templates of day 1, 17
impostor views) is pairs_first <= 14 and agree_ones <= 424. It refuses all five of A's views, which it
had not seen, each by at least 5 pairs and 9 of agree_ones (V-11).

The place stays `view_overlap` for the reason given in V-6. The interface of the layer did not change.

### V-10. How the thresholds were chosen (S8c2)
Data, three parts, all from `gm168-accuracy --features` in the mode `none`, except the third:
- templates of day 1 (as in V-7): 504 genuine touches, 2520 impostor comparisons; `none` accepts 446
  and 17;
- templates enrolled on the enrolment frames of day 2 (dark frame of day 2, target 12), the same
  touches: 504 genuine, 2520 impostor; `none` accepts 365 and 14. This doubles the impostor views and
  gives each finger a second template;
- the five impostor views reported by A (the accepting `view_flags` row of each), given to the script
  in a separate file with `--extra`. They are measured quantities of biometric data and are kept
  outside the repository, like the tables.

`tools/veto-fit.py --cv --extra EXTRA.tsv` on the twelve tables and the extra file reproduces the
thresholds. Procedure as in V-7: the unit is an accepting view; the threshold on a quantity is its most
extreme value over the 36 impostor views, moved outward by ceil(0.25 · IQR) over the 1285 accepting
views of genuine touches: 3 for pairs_first (IQR 10, most extreme impostor 12), 7 for agree_ones (IQR 26, most extreme
impostor 417). The script's estimate of genuine touches kept is 667 of 811 `none` accepts (both
template sets); the engine gives 378 + 309 = 687.

The pair of quantities was chosen by a search (on the templates of day 1 and A's views) over the quantities that are counts or are measured
over the whole common area (pairs_first, pairs, score, agree, ones, agree_ones, total, cover, near_pct
for completeness), in pairs and triples, with every impostor view (old and A's) to be refused. With the
same margins:
- pairs_first and agree_ones: 374 genuine estimated on the templates of day 1;
- a third quantity, pairs <= 18, adds 13 (387); not taken: each added quantity is one more way for
  an unseen finger to pass, and the gain is small;
- pairs_first and ones: 344; pairs_first and agree: 331; pairs alone with any partner: at most 320.
Also tried and not taken: keeping R1 and adding R2 beside it (refuse if either holds). It refuses
everything R1 did, but costs 26 more genuine touches by the estimate (348), and R1's condition adds
nothing on any impostor measured.

### V-11. Margins, cross-checks and A's five views (S8c2)
Margins, measured on the engine by moving the thresholds (`own`, both template sets, 2 × 3024
comparisons; genuine accepted / impostors accepted):

| thresholds | templates of day 1 | templates of day 2 |
|---|---|---|
| 15, 424 (chosen) | 378 / 0 | 309 / 0 |
| 12, 417 (no margin) | 419 / 0 | 331 / 0 |
| 12, 424 | 401 / 0 | 319 / 0 |
| 15, 417 | 408 / 0 | 326 / 0 |
| 11, 424 | 405 / 0 | 323 / 1 |
| 15, 416 | 409 / 1 | 329 / 0 |

The impostor views nearest to the rule have pairs_first = 12 and agree_ones = 417 (each limit is set by
a different view); one step further in either quantity lets one through. The chosen thresholds lie 3
pairs and 7 beyond them; 182 and 189 accepting genuine views lie in these margins. The margins cost 41
and 22 genuine touches. For comparison, R1 on the templates of day 2 (not measured in S8c): 314 genuine,
0 impostors; R2 costs 5 more there and 11 more on day 1 (389 → 378), the price of refusing A's five.

Cross-checks: the script fits the thresholds again without part of the data (both template sets, A's
views always in the fit) and counts on that part; the engine was run with each fold's thresholds on
both template sets. A finger left out is neither a template nor an impostor touch in the fit. "Closest"
is the impostor view of the part left out that is nearest to passing, by its smaller distance inside a
threshold (from the script).

| fit without | thresholds | genuine kept (engine) | impostors passing (engine) | closest impostor |
|---|---|---|---|---|
| left index | 15, 421 | 157 of 158 | 0 of 1648 (none: 6) | agree_ones by 4 |
| left little | 15, 424 | 130 of 146 | 0 of 1696 (none: 12) | pairs_first by 4 |
| left middle | 15, 422 | 92 of 133 | 0 of 1696 (none: 15) | pairs_first by 4 |
| right middle | 14, 424 | 110 of 130 | 0 of 1672 (none: 14) | pairs_first by 2 |
| right ring | 14, 424 | 73 of 113 | 0 of 1704 (none: 11) | pairs_first by 2 |
| right thumb | 15, 423 | 130 of 131 | 0 of 1664 (none: 4) | pairs_first by 4 |
| day 2 (fit on day 1) | 14, 422 | 378 of 422 | 0 of 2470 (none: 15) | pairs_first by 2 |
| day 1 (fit on day 2) | 15, 423 | 316 of 389 | 0 of 2570 (none: 16) | pairs_first by 4 |

No fold lets an impostor through; the thresholds move by at most 1 pair and 3 of agree_ones from the
full fit. One more fold: the fit without A's five views gives the same thresholds (15, 424) and refuses
the five by at least 6 pairs.

A's five views under R2: all refused, each inside both thresholds by at least 6 pairs and 9 of
agree_ones (the case by case table is in the stage report, not here: the values are measured on
biometric data). A view passes as soon as it leaves the rule on one quantity: the closest of the
five would need 7 more pairs or 10 more of agree_ones. Under R1 all five passed on pair_pct.
Limits as in V-8: one person, comparisons not independent; A's five views are fingers of that person
too (as far as this project knows).

### V-12. Rule R3, "few pairs, and nothing else for it" (S8c3; replaces R2) — superseded by R4, V-15, which adds an exception in b
At `view_overlap`, in the mode `own`, a view is refused when any of three clauses holds:

    a. pairs_first <= 4
    b. pairs_first <= 15 and agree_ones <= 423
    c. pairs_first <= 8  and cover >= 70

b is R2 (V-9) with its agreement threshold fitted again; a and c are new.

Why R2 was not enough. A checked R2 on ten fingers of days 1 and 2: the five views of S8c2 were refused,
but two other impostor comparisons passed, both against the template of the left ring finger, with
pairs_first 5 and 3 and agree_ones above the threshold of R2: ridges agreeing better than those of any
impostor in the fit, and very few pairs. R2 let a single quantity over the area (agree_ones) save a view however few its
pairs. Between fingers of one person the ridges can agree over a large area about as well as between two
touches of one finger, so at a handful of pairs that agreement is no evidence. With the two fingers
added for this stage (left thumb, left ring finger) the comparison against the left index finger is
reproduced here; five more impostor views of these fingers have agree_ones above 417 with 3 or 4 pairs.

What separates them. Among the accepting views with at most 9 pairs, the genuine ones nearly always have
a small common area (cover: median 54 to 59, nine in ten at most 87), and the impostors a large one
(median 100 to 102, up to 137; 137 is the whole window). A genuine alignment with few pairs is one where
the probe and the view barely overlap, so few points can pair at all. When the area is large and still
few points pair, they are not the same points: clause c. Every impostor view with agree_ones above 417
has cover 79 or more and at most 5 pairs. cover is a size, not a share: it does not grow by chance when
few points fall into the window, the weakness of R1 (V-9).

So with at most 8 pairs a view is kept only when its ridges agree better than any impostor measured
(b) and its common area is small (c): neither quantity over the area saves it alone. With at most 4
pairs nothing saves it (a). Clause a is a choice, not fitted: among the accepting views of the fit,
pairs_first <= 4 holds for 15 of the 1 634 genuine ones and for 8 of the 65 impostor ones (A's included);
it costs 2 genuine touches by the script's estimate and 1 on the engine (V-14). Each clause is
monotone: fewer pairs, lower agreement or a larger common area never turns a refusal into a pass.
pair_pct and near_pct are not used. The place and the interface of the layer did not change.

### V-13. How the thresholds were chosen (S8c3)
Data, all from `gm168-accuracy --features` in the mode `none`:
- eight fingers of one person (the six of S8c and, new, the left thumb and the left ring finger), each
  enrolled on day 1 and, separately, on day 2 (dark frame of that day, target 12); every touch of both
  days against both templates of its own finger and of the seven others. Templates of day 1: 670
  genuine touches, 4 690 impostor comparisons, `none` accepts 582 and 32; templates of day 2: 503 and
  24;
- the impostor views reported by A (outside the repository, `--extra`): the five of S8c2 and the three
  views of the two comparisons of S8c3 (one comparison had two accepting views).

`tools/veto-fit.py --cv --extra EXTRA.tsv` on the sixteen tables reproduces the thresholds (the form r3,
its default). Margins as before: ceil(0.25 · IQR) over the 1 634 accepting views of genuine touches:
3 for pairs_first, 7 for agree_ones, 9 for cover. The procedure (the top of the script): pairs_first of
b is the largest pairs_first among the 65 impostor views (12) plus its margin; for every bound of c the
impostor views that c refuses a full margin inside both of its thresholds are set aside, and the
threshold on agree_ones of b is the largest agree_ones of the rest plus its margin; of these, the
choice keeps most genuine touches. Every impostor view is so refused by a or b or c at least a full
margin inside each threshold of that clause. Result: c with pairs_first <= 8 and cover >= 70 (the
impostors it takes have at most 5 pairs and cover at least 79); b with agree_ones <= 423 (the
impostors it is left with have at most 416).

Other forms considered on the same data, every impostor to be refused with margins:
- R2 alone (b): agree_ones must rise above 434, threshold 441: 678 of 1 085 genuine touches estimated
  (R3: 877), 294 of the 446 of the six old fingers' day 1 templates (R3: 362);
- b with a higher floor a (pairs_first <= 5, <= 6): 853 and 819; the floor buys nothing measured
  beyond 4 and costs 24 and 58;
- c with a larger bound on pairs (9 to 15, cover >= 70) costs from 11 to 87; no impostor needs it.

### V-14. Margins, cross-checks, transfer to new fingers, A's views (S8c3)
Engine (`own`), both template sets, 2 × (670 genuine, 4 690 impostor comparisons); genuine accepted /
impostors accepted:

| thresholds (a; b; c) | templates of day 1 | templates of day 2 |
|---|---|---|
| 4; 15, 423; 8, 70 (chosen) | 499 / 0 | 418 / 0 |
| no a; 15, 423; 8, 70 | 500 / 0 | 418 / 0 |
| 4; 12, 423; 8, 70 (b without its margin on pairs) | 526 / 0 | 434 / 0 |
| 4; 15, 416; 8, 70 (b without its margin on agree_ones) | 525 / 0 | 433 / 0 |
| 4; 15, 423; 5, 70 (c without its margin on pairs) | 503 / 0 | 424 / 0 |
| 4; 15, 423; 8, 79 (c without its margin on cover) | 502 / 0 | 422 / 0 |
| 4; 12, 416; 5, 79 (no margins) | 550 / 0 | 454 / 0 |
| 4; 12, 415; 5, 79 | 551 / **1** | 465 / **2** |
| 4; 11, 416; 5, 79 | 554 / 0 | 458 / **1** |
| 4; 12, 416; 4, 79 | 550 / **1** | 455 / 0 |

Without any margin no impostor passes; one step further on agree_ones, on the pairs of b or on the
pairs of c lets one or two through. The margins cost 51 and 36 genuine touches. On the six fingers of
S8c with templates of day 1 (the comparison A asked for) R3 accepts 377 of 504 (R2: 378; the layer of
S8c0: 343).

All the cross-checks fit again without part of the data (both template sets; A's views stay in the
fit except in their own fold) and count on that part on the engine with the fold's thresholds. A finger
left out is neither a template nor a touch in the fit; the part counted is every comparison in which it
is the template or the touch. "Closest" is the impostor view of that part nearest to passing: over the
clauses that refuse it, the largest of its smallest distances inside a threshold, in margins (script).

| fit without | thresholds (a; b; c) | genuine kept (engine) | impostors passing (engine) | closest impostor |
|---|---|---|---|---|
| left index | 4; 15, 422; 8, 70 | 157 of 158 | 0 of 2300 (none: 14) | agree_ones by 6 |
| left little | 4; 15, 423; 8, 70 | 130 of 146 | 0 of 2372 (none: 15) | agree_ones by 8 |
| left middle | 4; 15, 422; 10, 93 | 92 of 133 | 0 of 2372 (none: 19) | agree_ones by 2 |
| left ring | 4; 15, 422; 9, 92 | 100 of 134 | 0 of 2372 (none: 18) | agree_ones by 2 |
| left thumb | 4; 15, 423; 8, 70 | 138 of 140 | 0 of 2300 (none: 10) | agree_ones by 7 |
| right middle | 4; 14, 423; 8, 70 | 107 of 130 | 0 of 2336 (none: 16) | pairs_first by 2 |
| right ring | 4; 14, 423; 8, 70 | 71 of 113 | 0 of 2384 (none: 14) | pairs_first by 2 |
| right thumb | 4; 15, 422; 8, 70 | 130 of 131 | 0 of 2324 (none: 6) | agree_ones by 7 |
| day 2 (fit on day 1) | 4; 14, 423; 8, 70 | 503 of 569 | 0 of 4592 (none: 27) | pairs_first by 2 |
| day 1 (fit on day 2) | 4; 15, 421; 10, 92 | 428 of 516 | 0 of 4788 (none: 29) | agree_ones by 1 |
| A's views | 4; 15, 423; 8, 70 | - | 0 of 7 | pairs_first by 3 |

No fold lets an impostor through. pairs_first of b moves by at most 1 and agree_ones by 2; the bound of c
moves from (8, 70) to (9 or 10, 92 or 93) when the one or two impostor views that fix it are left out.

Transfer to unseen fingers: fitted on the six fingers of S8c (and A's five views of S8c2, which came
from other fingers), counted on every comparison of the left thumb and the left ring finger, as template
or as touch, both template sets.

| rule | thresholds | genuine kept (engine) | impostors passing (engine) | closest impostor |
|---|---|---|---|---|
| R3, fitted on the six | 4; 15, 422; 7, 92 | 240 of 274 | 0 of 4340 (none: 25) | agree_ones by 2 |
| R2 of S8c2 (fitted on the six) | 15, 424 | 238 of 274 | **1** of 4340 | passes |

R2 fitted on the six fingers let through the comparison A found; R3 fitted on the same data refuses it
(by c, 2 pairs and 25 of cover inside) and every other impostor view of the two new fingers. The
nearest is refused by b with 2 of agree_ones to spare (it has 4 pairs, so a refuses it too).

A's views (S8c2 and S8c3) under R3: all refused, each by one clause at least a full margin inside
(the values case by case are in the stage report, not here). The two of S8c3 are refused by c, 3 and 5
pairs inside its bound on pairs and 47 and 44 above its bound on cover; the one at 3 pairs also by a.

Limits as before: one person, the comparisons are not independent, the thresholds are fitted on these
very comparisons. The weakest point is in the transfer and in three folds: clause c's bound on cover is
set by one or two impostor views, and when they are left out it moves to 92 or 93; the impostors of the
part left out were then still refused, but by b with 1 or 2 of agree_ones to spare.

### V-15. Rule R4: R3 with an exception in clause b, "unless the cascade judged it strong" (S8c4) — superseded by R5, V-17
At `view_overlap`, in the mode `own`, a view is refused when any of three clauses holds:

    a. pairs_first <= 4
    b. pairs_first <= 15 and agree_ones <= 423, unless strong = 2 and pairs >= 12 and agree >= 201
    c. pairs_first <= 8  and cover >= 70

a, c and the thresholds of b are those of R3 (V-12, V-13). strong is the verdict of the matcher's
acceptance cascade on the view (0, 1, 2), an input of the place `after_cascade`; the layer keeps it for
the call of `view_overlap` on the same view, which the matcher makes right after. A view whose cascade
did not run (the matcher's first check already gave 2) has no verdict there and gets no exception.

Why. A checked R3 on ten fingers (templates of day 1, touches of days 1 and 2): no impostor accepted,
but two fingers fell below the layer of S8c0 by more than one touch (the right ring finger, 39 against
42, and a finger this project does not have, 19 against 43). Nearly all the touches lost are refused
by b: views with 9 to 15 pairs whose agree_ones lies up to about 30 below its threshold. Here, on the
eight fingers, R3 loses 208 genuine touches (script estimate); 160 of them have a view that only b
refuses.

What separates them. Among the views lost in that band, no single quantity of the fit, taken a full
margin beyond the impostors that b must refuse, gives back more than a few touches (agree, score, ones,
total, net_sum: 2 to 13 of 208; a density pairs_first − cover/10: 31, the right ring finger 2). The
cascade's verdict does: among the 1 634 accepting views of genuine touches 720 have strong = 2, 765
strong = 1, 149 strong = 0; among the 57 accepting views of impostor touches none has 2, 9 have 1 and 48
have 0. The cascade weighs the pairs and the agreement together, with its own thresholds; at 2 it has
judged the alignment strong. Of the genuine touches R3 loses, 37 have such a view in the band.

The conditions pairs >= 12 and agree >= 201 cost nothing measured: every view with strong = 2 had at
least 12 pairs and agree at least 200 (one at 200). They are there for the impostor views reported by
A, whose verdict is not known: those that b must refuse have pairs 6 or 7, or agree 197 or 193, so each
is refused whatever its verdict, a full margin inside (3 pairs, 3 of agree). The exception never saves
a view from a or c, and it is monotone: a weaker verdict, fewer pairs or lower agree never turns a
refusal into a pass.

What it does not have is a margin on the verdict itself: it has three values, and the impostor views
with strong = 1 are one step from it. Two of them (both against the template of the right middle
finger, 13 pairs, agree 208 and 212) meet the other two conditions; b refuses them only because their
verdict is 1 (their agree_ones are 25 and 8 inside its threshold). The margins of R3 on pairs_first,
agree_ones and cover are unchanged for every impostor view.

Effect on the engine (templates of day 1 / day 2, genuine accepted, impostors accepted): R3 499 / 0 and
418 / 0, R4 514 / 0 and 432 / 0. By finger, templates of day 1, touches of both days: right ring finger
46 (R3 39, the layer of S8c0 42), left middle 52 (48), left ring 56 (54), right middle 61 (59); the
others unchanged. Script estimate 914 of 1 085 (R3 877). `tools/veto-fit.py` (form r4, now the default)
writes the exception as three clauses (b and strong <= 1, b and pairs <= 11, b and agree <= 200); the
fit of the thresholds of R3 is unchanged and gives the same values.

### V-16. Cross-checks of R4 (S8c4)
As in V-14: the thresholds of R3 fitted again without part of the data (they are the same as in V-14,
the exception is fixed), the engine with R4 and the fold's thresholds counted on the part left out, both
template sets. "Closest by margins" is that of V-14 (the margins on pairs_first, agree_ones and cover do
not change); "one verdict step" counts the impostor views of the part that b refuses only because their
verdict is 1 (with 2 they would pass).

| fit without | thresholds (a; b; c) | genuine kept, R4 (R3) | impostors passing | closest by margins | one verdict step |
|---|---|---|---|---|---|
| left index | 4; 15, 422; 8, 70 | 157 (157) of 158 | 0 of 2300 | agree_ones by 6 | 0 |
| left little | 4; 15, 423; 8, 70 | 131 (130) of 146 | 0 of 2372 | agree_ones by 8 | 1 |
| left middle | 4; 15, 422; 10, 93 | 105 (92) of 133 | 0 of 2372 | agree_ones by 2 | 0 |
| left ring | 4; 15, 422; 9, 92 | 107 (100) of 134 | 0 of 2372 | agree_ones by 2 | 0 |
| left thumb | 4; 15, 423; 8, 70 | 138 (138) of 140 | 0 of 2300 | agree_ones by 7 | 0 |
| right middle | 4; 14, 423; 8, 70 | 109 (107) of 130 | 0 of 2336 | pairs_first by 2 | 2 |
| right ring | 4; 14, 423; 8, 70 | 77 (71) of 113 | 0 of 2384 | pairs_first by 2 | 1 |
| right thumb | 4; 15, 422; 8, 70 | 130 (130) of 131 | 0 of 2324 | agree_ones by 7 | 0 |
| day 2 (fit on day 1) | 4; 14, 423; 8, 70 | 509 (503) of 569 | 0 of 4592 | pairs_first by 2 | 1 |
| day 1 (fit on day 2) | 4; 15, 421; 10, 92 | 451 (428) of 516 | 0 of 4788 | agree_ones by 1 | 1 |
| A's views | 4; 15, 423; 8, 70 | - | 0 of 7 | pairs_first by 3 | none can: pairs 6 or 7, or agree 197 or 193 |
| transfer: fit on the six of S8c, count the left thumb and left ring finger | 4; 15, 422; 7, 92 | 247 (240) of 274 | 0 of 4340 | agree_ones by 2 | 0 |

No fold lets an impostor through. The exception adds 0 to 23 genuine touches per fold and nowhere
changes how far inside its thresholds an impostor view is; what it adds is the dependence on the
verdict of the two views of V-15, which fall into four of the folds.

### V-17. Rule R5, "enough evidence" (S8e; replaces R4)
On the live sensor R4 accepted two of 280 touches of other fingers. All the measurements of V-6 to V-16 were
made on templates of a kind that a driver does not make (V-19). On driver-like templates the frame that was
accepted live is accepted by R4 in the measurement too: its view has 5 pairs of the first search, 6 of the
final alignment, agree_ones 425 (R4 refuses up to 423) and cover 50 (R4 refuses from 70).

At `view_overlap`, in the mode `own`, a view is now refused when

    E = agree_ones + 3 * pairs_first + 2 * pairs < 484

Why this form. The clauses of R4 are a staircase in pairs_first and agree_ones; its corners are where few pairs
and just enough agreement pass together. The impostor views lie under a slanted line instead: the best
agreement (430) comes with 3 pairs, the most pairs (13) with agree_ones 402 or less. A sum follows that line
with one threshold. At the same expected tail of the impostors (V-18, target 0.1) the share of genuine frames
accepted in `none` that is kept was: agree_ones + 5 * pairs_first 0.83, with the pairs of the final
alignment added 0.87; adding cover, score, pair_pct or the distortion marks brought at most 0.006 more and
was not taken. The staircase with full margins on both quantities (refuse up to 8 pairs, and up to 16
pairs with agree_ones up to 430, unless strong) keeps 862 of the 1 082 genuine frames of the eight
fingers, R5 908.

R5 does not use the verdict of the cascade, so the weak point of R4 (V-15: two impostor views one step from
the verdict that saves) is gone. With "unless strong = 2" added it would keep 20 more of the 1 340 genuine
frames; no impostor view of 303 had that verdict, but it has no margin of its own, and it was left out.

ones not measured. When the first check of M is already sure and the common area is large (cover at least
105), M does not compute zeros and ones; both are 0 then. The sum takes agree, the same measure on the other
plane, in place of ones. All 618 such views belong to genuine frames; their lowest E is 503. On strong views
with a large area where both are measured, ones − agree is between −12 and 8 in 98 % of them.

### V-18. How R5 was chosen, margin and cross-checks (S8e)
Data: eight fingers of one person, days 1 and 2, and the live recordings of the right index finger, mode
`none`, `gm168-accuracy --features`, all counts by frame. "Main": driver-like templates of day 1 and day 2
against the `touch` frames, and the two live templates against the two live impostor recordings: 11 294 impostor
frames, `none` accepts 106. "Held": combinations not looked at while the form was chosen (templates made of
the `touch` frames; the driver-like templates against the other fingers' enrolment frames; the live
templates against the eight fingers): 24 032 impostor frames, `none` accepts 191. The held set was then used,
with the main one, to set the threshold, so it is not an independent check of R5 as it stands.

`tools/veto-fit.py --cv --held ... --extra ...`: for each pair of weights the threshold is the evidence that
as many impostor frames would exceed 0.05 times on average (exponential tail of the upper quarter); among
the weights that keep at least 99 % of the genuine frames of the best pair, the smallest are taken. Result
3, 2 and 484. The highest impostor evidence is 474, then 469, 465, 464, 461; the scale of the tail is 4.7.
The eight impostor views reported by A have at most 463.

Engine, `own`, every frame an attempt (R4 on the same frames in brackets):

| set | genuine accepted | impostors accepted |
|---|---|---|
| templates of day 1 | 488 (509) of 670, none 577 | 0 (0) of 4 690 |
| templates of day 2 | 420 (443) of 670, none 505 | 0 (0) of 4 690 |
| live templates | - | 0 (1) of 1 914 |
| held | 1 904 of 2 642, none 2 163 | 0 (0) of 24 032 |

The engine and the estimate of the script agree on every frame of the main set.

| fit without | rule with 3, 2 | genuine kept | impostors passing | closest | free weights: rule | passing | closest |
|---|---|---|---|---|---|---|---|
| left index | 486 | 502 of 523 | 0 of 76 | 22 | 5, 3, 519 | 0 | 27 |
| left little | 485 | 387 of 454 | 0 of 63 | 11 | 4, 2, 492 | 0 | 7 |
| left middle | 486 | 196 of 268 | 0 of 43 | 27 | 3, 1, 471 | 0 | 23 |
| left ring | 491 | 216 of 342 | 0 of 75 | 32 | 4, 4, 523 | 0 | 30 |
| left thumb | 486 | 508 of 527 | 0 of 51 | 22 | 3, 2, 486 | 0 | 22 |
| right index (the live templates) | 486 | 224 of 228 | 0 of 68 | 21 | 4, 4, 525 | 0 | 26 |
| right middle | 480 | 332 of 386 | 0 of 60 | 6 | 3, 1, 467 | 0 | 6 |
| right ring | 484 | 172 of 259 | 0 of 57 | 15 | 4, 2, 491 | 0 | 9 |
| right thumb | 489 | 347 of 372 | 0 of 59 | 30 | 4, 4, 523 | 0 | 34 |
| frames of day 1 | 484 | 1292 of 1492 | 0 of 123 | 10 | 4, 1, 480 | 0 | 8 |
| frames of day 2 | 480 | 1443 of 1639 | 0 of 132 | 11 | 4, 4, 507 | **1** | −3 |
| held | 486 | 1873 of 2163 | 0 of 191 | 25 | 3, 4, 508 | 0 | 22 |
| main | 480 | 1048 of 1196 | 0 of 106 | 6 | 3, 2, 480 | 0 | 6 |

"of" counts the frames that `none` accepts. When a finger is left out, neither its templates nor its frames
are in the fit; impostor frames of the live recordings have no known finger, so when one of the eight
fingers is left out they stay in the fit. With free weights one fold lets one impostor through, by 3; the
weights 3, 2 were chosen on all the data, so the folds with fixed weights are a little favourable to them.

Price. By finger, templates of day 1, frames of both days, R4 → R5: left index 80 → 79, left little 77 → 73,
left middle 46 → 41, left ring 50 → 45, left thumb 75 → 70, right middle 61 → 64, right ring 47 → 43, right
thumb 73 → 73. Other thresholds, genuine frames for the templates of day 1 / day 2: 478: 510 / 434, 480:
507 / 427, 482: 499 / 421, 484: 488 / 420, 488: 477 / 413.

Limits: one person; the comparisons are not independent (the same frames against several templates); the
threshold rests on an assumed shape of the tail, fitted on 297 frames.

### V-19. `gm168-accuracy` measures as a driver does (S8e)
The former measurement offered every enrolment frame to the template. The driver takes one frame per touch, the
best one, and a template made so accepts more impostors: on the same frames `none` accepts 106 of 11 294
against 77 with the former enrolment. The driver's way (README, "Preprocessing") is now the default, the
former one is `--enroll-all`; with it R5 also accepts 0 impostors.
- Check: on the second live recording the tool, in the mode `own` with R4, accepted exactly one frame, the one
  the driver accepted live.
- All frames of a touch are tried, also after an accepted one, where a driver stops. The state that the
  engine carries from frame to frame (F.md §6.2, the history of M) can therefore differ from the live one.
- A touch in a recording is a gap in time. A finger lifted for less than 0.7 s is not seen: in the second live
  recording 150 touches of the driver make 149.
- Impostors are tried once. The former tool repeated them after every quarter of a session with the same
  template on a fresh engine, which gave the same answers.

## Public tree without learning (S8a, A-S8a, 2026-12-20)

### S8-1. What was removed
The public engine has one behaviour, the former mode `off`: IDENTIFY never returns an updated template.
Removed from the tree:
- the `ORIG=1` build: `src/tpl_orig.c`, `src/match_orig.c`, every `GM_ORIG` branch (the branch compiled
  without `ORIG=1` stayed), `build-orig/`, `tests/synth/I`, `tests/synth/expected-orig.sha256`;
- the learning modes `orig`, `ring-grow` and `ring`: `--learn`, `GM168_LEARN`, `gm_engine_set_learn`,
  `gm_t_learn_ring`, `gm_t_ring_init` and the `GM_T_RING*` names;
- what only learning used in T: section §4 of `src/tpl.c` (the rule of the ring with its overwrite step,
  the copy of a probe into a view, the row of links of a probe, РЕГ-О with its model search), ПЕРЕГР,
  the extra vertex of ЗАМЫК, `src/tpl_int.h` (its few shared definitions moved into `src/tpl.c`);
- `gm_mres_parse`: it read Кх for the learning cases of the T vectors and had no other caller;
- `tests/test_ring.c`, the learning cases in `tests/test_tpl.c`, the mode argument of
  `tools/synth-scripts.py`, the `study` half of `tools/oracle-t-case.sh`, the protocol part of
  `tools/oracle-synth-compare.py`.

The earlier section on the learning rule of the ring (R-1 to R-9) was removed from this file with the
code; the git history keeps it.

### S8-2. What stayed, byte for byte
- P, F, M, the enrolment of T, КАНОН and the protocol.
- ENROLL_FINISH answers GMTPL 3: GMTPL 2 with `scalar frozen`, `scalar ring` and `scalar ring_size` after
  `scalar canonical`, and order = identity. The engine writes frozen = N, ring = 0, ring_size = 0. The
  scalar names are part of the format (FORMATS §7.1К), so they stay in `src/match_io.c`,
  `src/engine.c` and `gm_mtpl`.
- The engine takes GMTPL 2 and GMTPL 3. `gm_mtpl_format` writes GMTPL 3 exactly when `frozen > 0`. The
  parser takes the three scalars only in a GMTPL 3 text; a text that omits or misplaces them fails the
  round trip of I.md §6 and answers 5.
- The validity of a GMTPL 3 record is what the mode `off` accepted: 1 ≤ frozen ≤ N, ring_size ≥ 0,
  frozen + ring_size = N; ring_size > 0: 0 ≤ ring < ring_size; ring_size = 0: ring = 0; order is the
  identity. So a template that an earlier build wrote in the mode `ring` (ring_size > 0) is still
  accepted and matched, and never updated. Narrowing the check to ring_size = 0 would have changed an
  answer of `off` from 0 to 5, which A-S8a §2 forbids. After the check the engine does not read the
  three scalars.
- A GMTPL 2 record used to get frozen = N in memory before M. M does not read these fields and nothing
  is written back, so the assignment was dropped.
- Lq of IDENTIFY is read and ignored. Step 8 (Пр* removed after a match) still happens.
- V of INIT is still "gm168-clean engine 0.8 (I.md v1, learning off)". The text is a reply of `off`,
  so it is kept; it remains true.
- The veto modes `full`, `no-pr`, `no-veto` of S7d (replaced in S8c0, see "The veto layer").

The check: `make check` gives 1451/1451 against the unchanged `tests/synth/expected.sha256`; and the
engine of `s7d-final` run with `--learn off` and the new engine answered the same bytes on random
request streams that also carried templates of the removed modes (S8a report).

### S8-3. Choices made here
- `--learn` is now an unknown option: exit code 2, like any other. `GM168_LEARN` is not read; a value
  left in the environment changes nothing.
- M without ОБН-Ш is the M of the default build since S7b (A-T-ring-2 §4): `order` is never re-sorted.
  The M vectors were made by the reference, which re-sorts; `test_match` compares `order`, so cases that
  take that path of Э9 are expected to differ there. No vectors were given for this stage, so this was
  not measured.
- `make test` runs P, F, M and the enrolment cases of T. The I vectors and the learning cases of T need
  the learning rule of the reference and are not run from this tree. `test_engine` stays: `make check`
  records the synthetic scenarios with it.
- `tests/synth/I-off` keeps its name, and its cases keep theirs (`enrol-verify-learn`,
  `learning-chain`): the case names are in the paths of `tests/synth/expected.sha256`, whose lines may
  not change. The scenarios send Lq = 1 and check that no template comes back.
- `gm168-ring-accuracy` became `gm168-accuracy`. Without modes its table lost the columns mode, updates,
  updates_bad and ring; `--touches` rows lost the column mode (`tools/veto-compare.py`, which read them, was removed in S8c0).
- `tools/oracle-i-case.py` is unchanged: it only drives the reference and lays out its answers.
  (Removed in S8d with the other `tools/oracle-*`, S8d-1.)

## Switch "no adaptation between frames" in P (S8p0, A-S8p0, 2026-12-22)

Removed in S8p1: its `off` behaviour became the only one (P-S1 to P-S4 below).

### P-A1. What `GM168_PP_ADAPT=off` does
A measurement switch; what stays in the public tree is decided after A's measurement. API:
`gm_pp_set_adapt` / `gm_pp_get_adapt` / `gm_pp_adapt_parse`, `gm_engine_set_pp_adapt`; the environment
variable is read by the engine program, `gm168-pp`, `gm168-session`, `gm168-accuracy` and `test_engine`
(`gm168-feat` and `gm168-match` do not run P). Values `on` (default, also unset or empty) and `off`;
anything else: exit code 2.

Off: the whole session state of P.md §6.1 is reset to the state of INIT before every frame (after the
П1 fill check, so an underfilled frame changes nothing) and again after it, so nothing is kept from one
frame to the next. The dark frame (D, MD) stays. A frame is therefore processed exactly as the first
frame after INIT, which is what `gm_pp_reset` before each frame gives with the switch on; the synthetic
test checks both this equality and independence from the order of the frames.

Chosen over switching off each use separately: it is one place, it cannot miss a piece of state, and
"the first frame after INIT" is a behaviour the tree already tests (`--reset-each`).

### P-A2. What happens to the checks that need the state
- 3.5 motion detection (PSUB, st, cnt): cnt = 0 at every frame, so the MAD comparison is never made and
  every frame counts as moving.
- 3.6 / 3.7 gain maps G2, G3 and the cnt < 5 branch: c0 = 0, the maps come from the current frame only
  (as on the first frame); G1 stays 8192 (n ≤ TN).
- 3.8 white reference S1: built from the current frame alone (n = 0 → 1); G1 is never recomputed from it.
- П7: thresholds of the n < 100 branch always (Td = 64); the П7.6 rerun with n = 5 still runs on the state
  of the current frame and is discarded with it.
- 8.2 artefact background Bm/nb/Cnt/Tc/av: the n < 2 branch always; one update from the current frame
  at most; 8.9а (needs nb > 20) never runs.
- 8.9 spot persistence Pc/k5: k5 = 0, so the persistence condition is Pc ≥ 0 — the check uses the current
  frame only.
- П10.2: threshold of the n < 100 branch always (T = 9).
- П11 comparison with the previous output and rollback of n/S1: never runs (n ≤ 1); PREV is not kept.

## P processes every frame on its own (S8p1, A-S8p1, 2026-12-22)

### P-S1. The only behaviour
A measured the engine on recorded touches with `GM168_PP_ADAPT=off` and decided that the public tree
keeps only this processing. The switch is gone: `gm_pp_set_adapt`, `gm_pp_get_adapt`,
`gm_pp_adapt_parse`, `gm_engine_set_pp_adapt` and the variable `GM168_PP_ADAPT`. `gm_pp_reset` is gone
too (there is nothing to reset), and with it `gm168-pp --reset-each`; `gm168-pp` prints the header
`# gm168-clean pp v2`. The state of a P session (`struct gm_pp`) is the dark frame D after the П1 fill
check; the mean dark level MD was never read and is gone. `gm_pp_frame` takes a `const gm_pp *`.

For every frame the result (rc, quality, coverage, image) equals the S8p0 result with the switch off.
The code was reduced from that behaviour, not rewritten: every branch the state could not reach was
removed, and the values the state always had were put in as constants.

### P-S2. What was removed
- Session state of P.md §6.1: n, S1, G1, G2, G3, cnt, st, PSUB, Bm, nb, Cnt, Tc, av, Pc, k5, lastCov,
  PREV and the frame-start copy for П11.
- 3.1 (initialisation per n), 3.5 motion detection against PSUB (no reference: every frame counts as
  moving), the averaging of 3.6 with earlier maps (c0 = 0, a map entry is the ratio r of this frame or
  8192), the 3.7 branch for cnt < 5 and n > TN, 3.8 averaging of S1 over frames and the recomputation and
  σ-smoothing of G1 from S1 (G1 is 8192; the exp-based kernel of §3.12.3 had no other user and is gone).
- П7: the thresholds for n ≥ 100 (Td = 56) and the repeat of П3 with n = 5 (П7.6). The repeat only
  refreshed state kept for later frames; its outputs were discarded. Its effect within the frame, skipping
  П10.2, is already implied by the "suspicious" verdict that triggers it (D-3).
- П8: 8.2 background model of artefacts (Bm, nb, Cnt, Tc, av) and 8.9а, which needs nb > 20; the spot
  persistence of 8.9 (Pc, k5): every spot of the frame counts, as Pc ≥ min(k5, 2) = 0 was always true.
- П10.2: the threshold for n ≥ 100 (T = 20).
- П11: comparison with the previous output and rollback of n and S1.

### P-S3. Simplifications that follow from G1 = 8192
With G1 = 8192, `(G1·P0 + 4096) >> 13` is P0, so the two passes of 3.6 compute the same map from the
same input: one pass, one map G = G2 = G3. Then P6 = P0 after 3.7, so the auxiliary output AUX of 3.9
equals NORM, and П7 works on NORM (or DS(NORM) when П6 switched). The white reference S1 of the frame is
nonzero exactly where 3.6 ran and |U32 − K1| < K2 (U32 is then in 401..3599), so 3.9 tests that
condition directly. D-1 (П3.7 truncation, 3.8 σ), D-2, D-6 (nb > 20, Td = 56), D-7 and D-8 (fg in 8.2)
describe code that no longer exists; D-3, D-4, D-5 and the other points of D-1 still apply.

### P-S4. Evidence of equality with S8p0 `off`
- Synthetic tree of `make check`: S8p0 (5a5c118) with `GM168_PP_ADAPT=off` and this tree give the same
  bytes for every file of P (both its session and fresh runs), F, T, M and I (1195 files besides P);
  the `gm168-accuracy` tables of `veto.sh` differ only by the removed line `# pp_adapt off`.
- 2208 perturbed synthetic frames (the 138 frames scaled, shifted, offset, with noise; rc 0, 10666,
  30001 and 50001 all occur): same rows and images.
- `tests/synth/expected.sha256` was re-recorded once, in the same commit as the change.
- `make test`: `test_pp` compares with the `fresh/` references of the P vectors only; the `session/`
  references include adaptation between frames.

## Preparation for publication (S8d, A-S8d, 2026-12-23)

### S8d-1. What changed
No behaviour changed by the points below; the one change of behaviour of this stage is M-7.
- `tools/oracle-compare.sh`, `oracle-i-case.py`, `oracle-mdump-case.sh`, `oracle-synth-compare.py` and
  `oracle-t-case.sh` are removed: they only drive the reference, which is not distributed.
- The marker `vendor-table` is now `spec-parameters`, with the reason for keeping the rows (M-4, T-3).
- Every source file names its copyright holders next to the SPDX line.
- README has one section on accuracy; it includes a check by the author of the specification on a
  recording of a third day that the choice of the rule never saw. (Those numbers were for R4
  and are gone since S8f: the section now gives the measurements of R5, V-17, V-18.)
