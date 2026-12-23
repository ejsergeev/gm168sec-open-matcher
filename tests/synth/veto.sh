#!/bin/sh
# SPDX-License-Identifier: LGPL-2.1-or-later
# Copyright (C) 2026 gm168-clean contributors
# The veto layer of M (src/veto.h) on the synthetic data:
#   1. the mode none gives on every M and I case the bytes listed in NONE (tests/synth/expected-none.sha256:
#      the M and I outputs without the rules of the layer; recorded again when M itself changes); the
#      files where the mode own (OUT/M, OUT/I, checked by run.sh) differs from none are counted;
#   2. gm168-accuracy --features writes a well-formed table: one header, every row with as many columns,
#      every place of the layer present, the same bytes on a second run;
#   3. gm168-accuracy enrols as a driver does: touches cut by time, one frame of each, the best one.
#
#   tests/synth/veto.sh BUILD OUT NONE      (OUT: the tree run.sh made)
set -eu
B=$1
O=$2
NONE=$3
D=$O/in/dark.raw16
V=$O.veto
fail=0
rm -rf "$V"
mkdir -p "$V/I/syn" "$V/M"

# 1a. M: the mdump cases again, in the mode none
n=0
for c in "$O"/M/*/; do
	c=$(basename "$c")
	mkdir -p "$V/M/$c"
	frames=$(grep -v '^#' "$O/M/$c/mdump.tsv" | cut -f1 | sed "s|^|$O/in/frames/|; s|\$|.raw16|")
	# shellcheck disable=SC2086
	GM168_VETO=none "$B/gm168-session" mdump --dark "$D" --template "$O/T/${c%%-*}/final.gmtpl" --out "$V/M/$c" \
		$frames > "$V/M/$c/mdump.tsv"
	n=$((n + 1))
done
echo "veto none: M, $n cases run"

# 1b. I: the protocol scenarios again, in the mode none
cp "$O/I/dark.raw16" "$V/I/"
for c in "$O"/I/syn/*/; do
	c=$(basename "$c")
	mkdir -p "$V/I/syn/$c/in"
	cp "$O/I/syn/$c/in/script" "$V/I/syn/$c/in/"
done
# the scenarios refer to frames as ../in/frames/…: OUT.veto/in
ln -s "$(cd "$O/in" && pwd)" "$V/in"
GM168_VETO=none RECORD=1 "$B/test_engine" "$V/I" > "$V/I.log" || { echo "veto none: test_engine failed"; fail=1; }
req=$(cat "$V"/I/syn/*/expected/requests.tsv | grep -vc '^#')
echo "veto none: I, $req requests run"

# 1c. the bytes of none against NONE; own against none
(cd "$V" && find M I -type f | LC_ALL=C sort | while read -r f; do sha256sum "$f"; done) > "$V/none.sha256"
if cmp -s "$V/none.sha256" "$NONE"; then echo "veto none: $(wc -l < "$NONE") M and I files, same bytes as expected"
else
	echo "veto none: differs from $NONE (- expected, + got):"
	diff "$NONE" "$V/none.sha256" | grep '^[<>]' | sed 's/^</-/; s/^>/+/' | head -20
	fail=1
fi
(cd "$O" && find M I -type f | LC_ALL=C sort | while read -r f; do sha256sum "$f"; done) > "$V/own.sha256"
LC_ALL=C sort "$V/none.sha256" > "$V/none.sorted"
LC_ALL=C sort "$V/own.sha256" > "$V/own.sorted"
echo "veto own: $(LC_ALL=C comm -13 "$V/none.sorted" "$V/own.sorted" | wc -l) of $(wc -l < "$V/own.sha256") M and I files differ from none"

# 2. the inputs of the layer, finger 0 enrolled, the others as impostors
mkdir -p "$V/acc/enroll" "$V/acc/genuine" "$V/acc/impostor"
F=$(cd "$O/in/frames" && pwd)
ln -s "$F"/syn-f0-enroll-* "$V/acc/enroll/"
ln -s "$F"/syn-f0-touch-* "$V/acc/genuine/"
ln -s "$F"/syn-f1-touch-0[0-4]* "$F"/syn-f2-touch-0[0-4]* "$V/acc/impostor/"
for r in 1 2; do
	"$B/gm168-accuracy" --enroll-all --dark "$D" --enroll "$V/acc/enroll" --impostor "$V/acc/impostor" \
		--features "$V/acc/features-$r.tsv" s="$V/acc/genuine" > "$V/acc/table-$r.tsv" ||
		{ echo "features: gm168-accuracy failed"; fail=1; }
done
T=$V/acc/features-1.tsv
cmp -s "$T" "$V/acc/features-2.tsv" || { echo "features: two runs differ"; fail=1; }
widths=$(awk -F'\t' '{ print NF }' "$T" | sort -u | wc -l)
[ "$widths" -eq 1 ] || { echo "features: rows of different width"; fail=1; }
rows=$(($(wc -l < "$T") - 1))
[ "$rows" -gt 0 ] || { echo "features: no rows"; fail=1; }
for p in after_cascade view_overlap view_flags frame_strong; do
	awk -F'\t' -v p=$p '$6 == p { n++ } END { exit !n }' "$T" || { echo "features: no call of $p"; fail=1; }
done
echo "features: $rows rows, $(head -1 "$T" | awk -F'\t' '{ print NF }') columns, deterministic"

# 3. The enrolment of a driver. The enrolment frames of finger 0 as touches 2 s apart, each touch made of
# the frame and, 0.3 s later, the dark frame, which is not usable: the template must be the one made of the
# good frames alone.
mkdir -p "$V/drv/one" "$V/drv/two"
dark=$(cd "$(dirname "$D")" && pwd)/$(basename "$D")
: > "$V/drv/times.tsv"
k=0
for f in "$F"/syn-f0-enroll-*; do
	b=$(basename "$f")
	ln -s "$f" "$V/drv/one/$b"
	ln -s "$f" "$V/drv/two/$b"
	ln -s "$dark" "$V/drv/two/$b.dark"
	printf 'one/%s\t%d.0\ntwo/%s\t%d.0\ntwo/%s.dark\t%d.3\n' "$b" $((2 * k)) "$b" $((2 * k)) "$b" $((2 * k)) >> "$V/drv/times.tsv"
	k=$((k + 1))
done
for f in "$V"/acc/genuine/*; do printf '%s\t%d.0\n' "$(basename "$f")" $((2 * k)); k=$((k + 1)); done >> "$V/drv/times.tsv"
for d in one two; do
	"$B/gm168-accuracy" --dark "$D" --times "$V/drv/times.tsv" --enroll "$V/drv/$d" --touches "$V/drv/$d.touches" \
		s="$V/acc/genuine" > "$V/drv/$d.tsv" || { echo "driver enrolment: gm168-accuracy failed"; fail=1; }
done
cmp -s "$V/drv/one.touches" "$V/drv/two.touches" || { echo "driver enrolment: a worse frame of a touch changes the template"; fail=1; }
# all in one touch: one view
"$B/gm168-accuracy" --dark "$D" --times "$V/drv/times.tsv" --gap 1000 --enroll "$V/drv/one" s="$V/acc/genuine" > "$V/drv/gap.tsv"
views=$(awk -F'\t' '$2 == "enrol" { print $11 }' "$V/drv/gap.tsv")
[ "$views" = 1 ] || { echo "driver enrolment: one touch gave $views views"; fail=1; }
# a frame without a time is an error
if "$B/gm168-accuracy" --dark "$D" --times "$V/drv/times.tsv" --enroll "$V/acc/impostor" s="$V/acc/genuine" > /dev/null 2>&1; then
	echo "driver enrolment: a frame without a time was accepted"; fail=1
fi
awk -F'\t' '$2 == "enrol" { print "driver enrolment: " $15 " touches, " $16 " added, " $11 " views; ok if no line above" }' "$V/drv/one.tsv"
exit $fail
