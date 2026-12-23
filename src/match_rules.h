/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* spec-parameters of module M (match_rules.c): the threshold rows of SPEC/M.md §3.8 and §5.3.2, numeric
 * thresholds from the behavioural specification of the device's matcher, needed for the decisions to
 * agree with the behaviour of the device. Origin: PROVENANCE.md. */
#ifndef GM168CLEAN_MATCH_RULES_H
#define GM168CLEAN_MATCH_RULES_H

#include <stdint.h>

#define GM_M_INF 268435455
extern const int32_t GM_M_PA[22], GM_M_PB[22], GM_M_OC1[8], GM_M_OC2[8], GM_M_OC3[8];
extern const int32_t GM_M_TP1[10], GM_M_TP2[10], GM_M_TP3[10];

#endif
