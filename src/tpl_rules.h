/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* spec-parameters of module T (tpl_rules.c): the thresholds of SPEC/T.md §2.4 step 6 and §4.5 step 6,
 * numeric thresholds from the behavioural specification of the device's matcher, needed for the
 * decisions to agree with the behaviour of the device. Origin: PROVENANCE.md. */
#ifndef GM168CLEAN_TPL_RULES_H
#define GM168CLEAN_TPL_RULES_H

int gm_t_rule_regz(int inl, int rel, int cov); /* РЕГ-З: link accepted */
int gm_t_rule_rego(int inl, int s, int rel);   /* РЕГ-О: link accepted */

#endif
