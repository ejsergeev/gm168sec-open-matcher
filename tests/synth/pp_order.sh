#!/bin/sh
# SPDX-License-Identifier: LGPL-2.1-or-later
# Copyright (C) 2026 gm168-clean contributors
# Module P processes every frame on its own (A-S8p1): its output for a frame does not depend on the
# frames processed before it. On the synthetic frames:
#   1. the same frames in three orders give the same rc, quality, coverage and image for every frame;
#   2. every frame run alone (a new session per frame) gives the same as in the one-session run of
#      run.sh (OUT/P, checked there against the expected list).
#
#   tests/synth/pp_order.sh BUILD OUT      (OUT: the tree run.sh made)
set -eu
B=$1
O=$2
D=$O/in/dark.raw16
A=$O.order
fail=0
rm -rf "$A"
mkdir -p "$A"

# three orders of the same frames: sorted, reversed, odd positions then even positions reversed
ls "$O"/in/frames/*.raw16 | LC_ALL=C sort > "$A/order1"
LC_ALL=C sort -r "$A/order1" > "$A/order2"
{ awk 'NR % 2 == 1' "$A/order1"; awk 'NR % 2 == 0' "$A/order1" | LC_ALL=C sort -r; } > "$A/order3"
nf=$(wc -l < "$A/order1")
rows() { grep -v '^#' "$1" | LC_ALL=C sort; }

# 1
for k in 1 2 3; do
	mkdir -p "$A/o$k"
	# shellcheck disable=SC2046
	"$B/gm168-pp" --dark "$D" --out "$A/o$k" $(cat "$A/order$k") > "$A/o$k.tsv"
	rows "$A/o$k.tsv" > "$A/o$k.rows"
done
same=1
for k in 2 3; do
	cmp -s "$A/o1.rows" "$A/o$k.rows" || same=0
	diff -r "$A/o1" "$A/o$k" > /dev/null || same=0
done
if [ $same = 1 ]; then echo "pp order: $nf frames, 3 orders, same rc/quality/coverage/image for every frame"
else echo "pp order: the output depends on the order of the frames"; fail=1; fi

# 2
mkdir -p "$A/alone"
: > "$A/alone.tsv"
while read -r f; do
	"$B/gm168-pp" --dark "$D" --out "$A/alone" "$f" | grep -v '^#' >> "$A/alone.tsv"
done < "$A/order1"
LC_ALL=C sort "$A/alone.tsv" > "$A/alone.rows"
rows "$O/P/pp.tsv" > "$A/run.rows"
same=1
cmp -s "$A/alone.rows" "$A/run.rows" || same=0
for f in "$O"/P/*.pgm; do cmp -s "$f" "$A/alone/$(basename "$f")" || same=0; done
if [ $same = 1 ]; then echo "pp order: every frame alone equals the one-session run, $nf frames"
else echo "pp order: a frame alone differs from the one-session run"; fail=1; fi

exit $fail
