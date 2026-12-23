#!/bin/sh
# SPDX-License-Identifier: LGPL-2.1-or-later
# Copyright (C) 2026 gm168-clean contributors
# Public tests on synthetic data (no biometric data, no external files).
#
#   tests/synth/run.sh BUILD OUT EXPECTED            make the outputs and check them against EXPECTED
#   tests/synth/run.sh BUILD OUT EXPECTED --record   make the outputs and rewrite EXPECTED
#
# BUILD holds the built tools (make all); EXPECTED is tests/synth/expected.sha256. OUT is created from scratch:
#   in/       synthetic dark frames and touches (synthgen, fixed seed)
#   P/        gm168-pp, every frame on its own                                 (FORMATS §5.1, §9)
#   F/        gm168-feat in both modes, session and fresh                      (F.md §8)
#   T/<case>  gm168-session enroll --dump: one enrolment per case               (T.md §7)
#   M/<case>  gm168-session mdump against the template enrolled in T/          (M.md §8)
#   I/syn/<case>  protocol scenarios tests/synth/I-off/<case>/script, answers of this engine (FORMATS §11)
# Every file in OUT is listed with its sha256; the list must equal EXPECTED.
set -eu
B=$1
O=$2
EXP=$3
MODE=${4:-check}
HERE=$(cd "$(dirname "$0")" && pwd)
rm -rf "$O"
mkdir -p "$O/in/frames" "$O/P"
"$B/synthgen" "$O/in"
D=$O/in/dark.raw16
fr() { for n in "$@"; do printf '%s ' "$O/in/frames/syn-$n.raw16"; done; }

# P
"$B/gm168-pp" --dark "$D" --out "$O/P" "$O"/in/frames/*.raw16 > "$O/P/pp.tsv"

# F, on the images of P
for m in enroll match; do
	for r in "" -fresh; do
		mkdir -p "$O/F/$m$r"
		"$B/gm168-feat" --pp "$O/P/pp.tsv" --mode $m ${r:+--reset-each} --out "$O/F/$m$r" \
			"$O"/P/*.pgm > "$O/F/$m$r/feat.tsv"
	done
done

# T: enrolments (special frames in f0; f2 reaches the target; f1 with target 5)
seq2() { i=$1; while [ "$i" -le "$2" ]; do printf '%02d ' "$i"; i=$((i + 1)); done; }
enr() { for i in $(seq2 0 21); do printf 'f%s-enroll-%s ' "$1" "$i"; [ "$i" = 03 ] && printf 'f%s-enroll-03x ' "$1"; done; }
t_case() { # name target frames...
	n=$1 t=$2
	shift 2
	mkdir -p "$O/T/$n"
	# shellcheck disable=SC2046
	"$B/gm168-session" enroll --dark "$D" --target "$t" --dump "$O/T/$n" $(fr "$@") > "$O/T/$n/enroll-report.tsv"
}
# shellcheck disable=SC2046
t_case f0 12 x-zero x-faint $(enr 0) x-corner x-nofinger x-spikes
# shellcheck disable=SC2046
t_case f1 5 $(enr 1)
# shellcheck disable=SC2046
t_case f2 12 $(enr 2)
# shellcheck disable=SC2046
t_case f3 12 $(enr 3)

# M: every finger's template against its own touches and against the other fingers' touches
for k in 0 1 2 3; do
	own="" other=""
	for i in $(seq2 0 9); do own="$own f$k-touch-$i"; done
	for j in 0 1 2 3; do [ $j = $k ] || for i in $(seq2 0 4); do other="$other f$j-touch-$i"; done; done
	[ $k = 0 ] && own="$own x-faint x-zero x-nofinger x-spikes"
	for c in genuine impostor; do
		mkdir -p "$O/M/f$k-$c"
		[ $c = genuine ] && set -- $own || set -- $other
		# shellcheck disable=SC2046
		"$B/gm168-session" mdump --dark "$D" --template "$O/T/f$k/final.gmtpl" --out "$O/M/f$k-$c" $(fr "$@") \
			> "$O/M/f$k-$c/mdump.tsv"
	done
done

# I: protocol scenarios, recorded from this engine
mkdir -p "$O/I/syn"
cp "$D" "$O/I/dark.raw16"
for s in "$HERE/I-off"/*/script; do
	c=$(basename "$(dirname "$s")")
	mkdir -p "$O/I/syn/$c/in"
	cp "$s" "$O/I/syn/$c/in/script"
done
RECORD=1 "$B/test_engine" "$O/I" > /dev/null

# the list
(cd "$O" && find . -type f | LC_ALL=C sort | sed 's|^\./||' | while read -r f; do sha256sum "$f"; done) > "$O.sha256"
if [ "$MODE" = --record ]; then
	cp "$O.sha256" "$EXP"
	echo "recorded $(wc -l < "$O.sha256") files into $EXP"
	exit 0
fi
n=$(wc -l < "$EXP")
LC_ALL=C sort "$EXP" > "$O.exp.sorted"
LC_ALL=C sort "$O.sha256" > "$O.got.sorted"
ok=$(LC_ALL=C comm -12 "$O.exp.sorted" "$O.got.sorted" | wc -l)
if [ "$ok" -eq "$n" ] && [ "$(wc -l < "$O.sha256")" -eq "$n" ]; then
	echo "synthetic tests: $ok/$n files ok"
	exit 0
fi
echo "synthetic tests: $ok/$n files ok; differences (- expected, + got):"
LC_ALL=C diff "$EXP" "$O.sha256" | grep '^[<>]' | sed 's/^</-/; s/^>/+/' | head -40
exit 1
