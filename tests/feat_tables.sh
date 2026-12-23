#!/bin/sh
# SPDX-License-Identifier: LGPL-2.1-or-later
# Copyright (C) 2026 gm168-clean contributors
# Tables T1–T4 of module F (SPEC/F-tables.md v2): the tables compiled into the library must equal the
# ones rebuilt by this build, and their sha256 must equal tests/feat_tables.sha256.
#
#   tests/feat_tables.sh BUILD OUT
set -eu
B=$1
O=$2
HERE=$(cd "$(dirname "$0")" && pwd)
rm -rf "$O"
mkdir -p "$O"
"$B/test_feat_tables" "$O"
(cd "$O" && sha256sum T1.bin T2.bin T3.bin T4.bin) > "$O.sha256"
if cmp -s "$O.sha256" "$HERE/feat_tables.sha256"; then
	echo "feat tables: 4/4 checksums match"
else
	echo "feat tables: checksums differ from tests/feat_tables.sha256:"
	diff "$HERE/feat_tables.sha256" "$O.sha256" || true
	exit 1
fi
