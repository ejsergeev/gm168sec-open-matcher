# SPDX-License-Identifier: LGPL-2.1-or-later
# Copyright (C) 2026 gm168-clean contributors
CC ?= cc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -D_DEFAULT_SOURCE -fwrapv
CPPFLAGS += -Iinclude
# The tables of module F are computed at build time by a program that runs on the build machine.
HOSTCC ?= $(CC)
HOSTCFLAGS ?= $(CFLAGS)
# Acceptance vectors (recorded sessions, not distributed): make test VECTORS_ROOT=.../vectors/dev,
# or each module's directory on its own. Without them only `make check` (synthetic) runs.
VECTORS_ROOT ?=
VECTORS ?= $(if $(VECTORS_ROOT),$(VECTORS_ROOT)/P)
VECTORS_F ?= $(if $(VECTORS_ROOT),$(VECTORS_ROOT)/F)
VECTORS_M ?= $(if $(VECTORS_ROOT),$(VECTORS_ROOT)/M)
VECTORS_T ?= $(if $(VECTORS_ROOT),$(VECTORS_ROOT)/T)
need = @if [ -z "$(1)" ]; then echo "$(2): no vectors given. Run: make $(2) VECTORS_ROOT=/path/to/vectors/dev"\
	"(or set $(3)); the public tests are 'make check'."; exit 2; fi
B := build
VECTESTS := $(B)/test_pp $(B)/test_feat $(B)/test_match $(B)/test_tpl
SYNTH_EXPECTED := tests/synth/expected.sha256
LIBOBJ = $(addprefix $(B)/,pp.o feat.o feat_tables_gen.o common.o match.o match_io.o match_rules.o veto.o tpl.o tpl_rules.o engine.o)
HDRS = include/gm168clean.h src/internal.h src/feat_tables.h src/match_rules.h src/veto.h src/match_int.h src/tpl_rules.h

all: $(addprefix $(B)/,gm168-pp gm168-feat gm168-match gm168-matchd-engine-clean gm168-session gm168-accuracy test_engine test_feat_tables test_veto synthgen)

$(B)/%.o: src/%.c $(HDRS) | $(B)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

# F-tables.md v2: src/feat_tables.c computes T1–T4, gen-feat-tables prints them as C source.
$(B)/gen-feat-tables: tools/gen-feat-tables.c src/feat_tables.c src/feat_tables.h | $(B)
	$(HOSTCC) $(CPPFLAGS) $(HOSTCFLAGS) tools/gen-feat-tables.c src/feat_tables.c -lm -o $@

$(B)/feat_tables_gen.c: $(B)/gen-feat-tables
	$(abspath $<) > $@.tmp
	mv $@.tmp $@

$(B)/feat_tables_gen.o: $(B)/feat_tables_gen.c src/feat_tables.h
	$(CC) $(CPPFLAGS) -Isrc $(CFLAGS) -c $< -o $@

# Rebuilds the tables with the flags of this build and compares them with the compiled-in ones.
$(B)/test_feat_tables: tests/test_feat_tables.c src/feat_tables.c src/feat_tables.h $(B)/feat_tables_gen.o
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_feat_tables.c src/feat_tables.c $(B)/feat_tables_gen.o -lm -o $@

$(B)/gm168-%: tools/gm168-%.c tools/pgm.h $(LIBOBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c %.o,$^) -o $@

$(B)/test_%: tests/test_%.c tools/pgm.h $(LIBOBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c %.o,$^) -o $@

$(B)/synthgen: tests/synth/synthgen.c | $(B)
	$(CC) $(CFLAGS) $< -o $@

$(B):
	mkdir -p $(B)

# The I vectors were made with the learning rule of the reference, which this tree does not have: they
# are not run from here. test_tpl checks the enrolment cases of the T vectors only.
test: $(VECTESTS)
	$(call need,$(VECTORS),test,VECTORS)
	$(call need,$(VECTORS_F),test,VECTORS_F)
	$(call need,$(VECTORS_M),test,VECTORS_M)
	$(call need,$(VECTORS_T),test,VECTORS_T)
	./$(B)/test_pp $(VECTORS)
	./$(B)/test_feat $(VECTORS_F)
	./$(B)/test_match $(VECTORS_M)
	./$(B)/test_tpl $(VECTORS_T)

test-pp: $(B)/test_pp
	$(call need,$(VECTORS),test-pp,VECTORS)
	./$(B)/test_pp $(VECTORS)

test-feat: $(B)/test_feat
	$(call need,$(VECTORS_F),test-feat,VECTORS_F)
	./$(B)/test_feat $(VECTORS_F)

test-match: $(B)/test_match
	$(call need,$(VECTORS_M),test-match,VECTORS_M)
	./$(B)/test_match $(VECTORS_M)

test-tpl: $(B)/test_tpl
	$(call need,$(VECTORS_T),test-tpl,VECTORS_T)
	./$(B)/test_tpl $(VECTORS_T)

check: all
	sh tests/feat_tables.sh $(B) $(B)/tables
	./$(B)/test_veto
	sh tests/synth/run.sh $(B) $(B)/synth $(SYNTH_EXPECTED)
	sh tests/synth/veto.sh $(B) $(B)/synth tests/synth/expected-none.sha256
	sh tests/synth/pp_order.sh $(B) $(B)/synth

check-record: all
	sh tests/synth/run.sh $(B) $(B)/synth $(SYNTH_EXPECTED) --record

clean:
	rm -rf build

.PHONY: all check check-record test test-pp test-feat test-match test-tpl clean
