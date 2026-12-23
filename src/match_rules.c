/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* spec-parameters: the threshold rows of module M, SPEC/M.md §3.8 (ПА, ПБ, ОЦ1–ОЦ3) and §5.3.2
 * (ТП1–ТП3). Numeric thresholds from the behavioural specification of the device's matcher, taken as
 * parameters: they are needed for the decisions to agree with the behaviour of the device. Origin:
 * PROVENANCE.md. Keep every such row of M in this file. */
#include "match_rules.h"

#define INF GM_M_INF

const int32_t GM_M_PA[22] = { INF, INF, INF, 226, 224, 224, 221, 215, 212, 208, 204,
			      200, 195, 190, 190, 190, 180, 180, 180, 180, 180, 180 };
const int32_t GM_M_PB[22] = { INF, INF, INF, INF, INF, 226, 222, 215, 213, 210, 205,
			      203, 200, 198, 197, 195, 193, 191, 184, 182, 182, 181 };
const int32_t GM_M_OC1[8] = { INF, INF, 209, 208, 208, 207, 207, 207 };
const int32_t GM_M_OC2[8] = { INF, 206, 201, 196, 185, 185, 185, 185 };
const int32_t GM_M_OC3[8] = { INF, INF, INF, 207, 205, 203, 196, 187 };

const int32_t GM_M_TP1[10] = { INF, 207, 205, 202, 201, 195, 185, 185, 185, 185 };
const int32_t GM_M_TP2[10] = { INF, 203, 203, 203, 203, 202, 201, 200, 192, 184 };
const int32_t GM_M_TP3[10] = { INF, 95, 88, 82, 75, 65, 55, 55, 55, 55 };
