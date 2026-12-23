/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* spec-parameters: the acceptance thresholds of module T, SPEC/T.md §2.4 step 6 (РЕГ-З) and §4.5
 * step 6 (РЕГ-О). Numeric thresholds from the behavioural specification of the device's matcher, taken
 * as parameters: they are needed for the decisions to agree with the behaviour of the device. Origin:
 * PROVENANCE.md. */
#include "tpl_rules.h"

int gm_t_rule_regz(int inl, int rel, int cov)
{
	return (inl >= 7 && rel >= 209 && cov >= 65) || inl >= 11 || (rel >= 216 && inl >= 6);
}

int gm_t_rule_rego(int inl, int s, int rel)
{
	return inl > 14 || (inl > 9 && (s > 210 || rel > 204)) || (inl > 6 && (s > 220 || rel > 209)) ||
	       (inl > 4 && (s > 228 || rel > 214));
}
