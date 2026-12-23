# Provenance of gm168-clean

This document records how gm168-clean was written, so that anyone can judge for themselves what it is
derived from. It is a factual record by the project owner. It is not legal advice and makes no claim
about patents.

## What this is

gm168-clean is an independent implementation of a fingerprint matcher for the Goodix GM168SEC sensor
(USB 27c6:589a), under LGPL-2.1-or-later. It works with the `libfprint-goodix-gm168sec` driver and
removes the need for the vendor's Windows matching engine. The project is not affiliated with Goodix.

## Where the knowledge came from

The sensor's frames are tiny (80×64 pixels), and no public matcher handled them well. To learn what a
working matcher for this sensor has to do, the vendor's matching engine, taken from the owner's own
licensed Windows installation on the owner's own laptop, was studied by reverse engineering. That is
stated plainly here because it is the fact on which everything else rests.

The purpose was interoperability: to make a sensor the owner bought work under Linux. The study was
kept separate from the writing of the code by the clean-room process below, so that the code is written
from a description of behaviour and not from the vendor's program.

## Clean-room process

| Role | Had access to | Produced |
|---|---|---|
| A, specification author | the vendor engine and a private test reference ("oracle") built around it | a written specification, test vectors, answers to questions, acceptance measurements |
| B, auditor (the project owner) | the specification and the rules | approval of every hand-over |
| C, clean developer | only the hand-over directory and public sources | all source code of gm168-clean, test reports, questions |

- Roles A and C were carried out by AI coding assistants directed by the project owner; B is the owner.
  The two roles ran as separate sessions under separate Linux accounts. C's account had no read access
  to A's files, to the vendor engine or to the reference's sources. A and C never exchanged anything
  except through one hand-over directory; every hand-over was logged with its SHA-256.
- The specification describes behaviour in prose, formulas, parameters and integer-arithmetic rules. It
  contains no code, no decompiler names, addresses or structure offsets. Each version was checked for
  such material and approved by B before hand-over.
- C was forbidden to disassemble, decompile, trace or inspect any vendor binary. During the first
  stages C could run the reference as a black box on inputs and read its outputs.
- Fingerprint images are biometric data. They were used locally only and are not part of this
  repository or its tests. The public tests use synthetic frames.

The specification, the test vectors, the reference and the project log are kept privately and are not
distributed.

## Stages

| Stage | What | Result |
|---|---|---|
| S1–S5 (Dec 11–12, 2026) | modules P (preprocessing), F (features), M (matching), T (template), I (engine protocol) | each module agreed bit for bit with the reference on development vectors and on held-out vectors C never received |
| S6 (Dec 12) | live test through fprintd | genuine 30/30, impostor 0/30 |
| S7 (Dec 12–13) | preparation for publication, synthetic public tests | — |
| S8a (Dec 20) | removed: the build that reproduced the vendor's template learning, all learning modes, unreachable rule blocks | outputs unchanged |
| S8b (Dec 20) | the four tables of module F are built from formulas instead of being stored as numbers | tables and outputs unchanged, bit for bit |
| S8c0 (Dec 22) | removed: the vendor's refusal ("veto") rule programs and their tables; an empty own layer with defined inputs put in their place | — |
| S8p (Dec 22) | preprocessing made stateless between frames (the session-adaptive calibration was removed) | — |
| S8c (Dec 22–23) | own veto layer, written and fitted by a fresh C session that had never seen the vendor's rules, on the owner's recordings | superseded by S8e |
| S8d (Dec 23) | tidy-up for publication | outputs unchanged |
| S8e (Dec 23) | a live test showed that the measurements had built templates differently from the driver; the measuring tool was corrected and the veto rule fitted again (one rule, DECISIONS V-17) | see "Accuracy" |

After S8c0 the engine no longer agrees bit for bit with the vendor engine, by design: the refusal rules
are this project's own, and preprocessing no longer adapts between frames.

## What in the code still comes from the specification of the device's behaviour

- The data formats and the engine protocol, as needed to work with the driver.
- The structure of the algorithms as described in the specification (which follows widely published
  techniques: difference-of-Gaussians keypoints, gradient-histogram descriptors, binary descriptors
  compared by Hamming distance, geometric consensus, multi-view templates).
- Numeric thresholds of modules M and T, in the files marked `spec-parameters`
  (`src/match_rules.c`, `src/tpl_rules.c` and their headers). They are individual parameters taken
  from the specification so that decisions agree with the device's behaviour.

What does not: the vendor's rule programs and tables (removed in S8a–S8c0), the tables of module F
(now formulas), the template learning (removed), the session-adaptive calibration (removed), and the
veto rule (this project's own, DECISIONS V-6…V-19).

No vendor code, binary, table file or image is in this repository.

## Accuracy — what was measured and what was not

All recordings are of one person (the owner): ten fingers, three days, three live sessions. "Impostor"
means another finger of the same person. No other people were measured.

A first version of the veto rule was fitted and checked on templates built from every enrolment frame,
which is not how the driver enrols (it takes the best frame of each touch). In a live test that rule
accepted 2 of 280 touches by other fingers. The measuring method was corrected to replay the driver
exactly, and the rule was fitted again. The figures below are for the final rule and the corrected method.

- The rule was fitted on eight fingers (days 1–2) and two live sessions.
- Independent check by role A, with its own replay tool, on data the fitting did not see (day 3, two
  further fingers) and on the data it did: 27 driver-style templates against the other fingers' touches
  of all three days: 0 accepted of about 37 000 frame–template comparisons; against the other fingers'
  enrolment frames: 0 of about 41 400.
- Live, through fprintd, with a template the installed engine enrolled itself, in a session the fitting
  never saw: 0 of 150 touches by other fingers accepted; 30 of 30 touches by the enrolled finger accepted.
- Genuine touches of day 3 (545): 399 accepted with the day-1 template, 390 with day 2, 453 with day 3.
- For comparison, the vendor's rule set measured the same way: 352, 366 and 430 genuine, and 1 impostor
  frame accepted of about 37 000.
- Known weakness: ring and little fingers (as low as 23 of 61).

Zero of about 80 000 would bound the false-accept rate near 0.004 % (95 %) only if the comparisons were
independent, and they are not. Treat the figures as indicative.

## Publication form

The public repository is a single snapshot of the tree, without the development history. The history
(private repository, tag `s7d-final` and later stage commits) and the project log are kept by the owner.
The snapshot corresponds to stage commit `a1c88c4` of the publication line.

## Patents and trademarks

No freedom-to-operate statement is made. The owner reviewed a number of patent families while preparing
this release and removed or changed some features as a precaution (template learning, session-adaptive
calibration); that review is not exhaustive and is not legal advice. Anyone distributing or using this
software should make their own assessment for their jurisdiction.

Goodix and GM168SEC are names of their owners and are used only to say what the software works with.
