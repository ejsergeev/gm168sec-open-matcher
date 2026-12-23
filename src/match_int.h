/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* Procedures of module M (SPEC/M.md §2, §6) used by module T (SPEC/T.md §0.4), unchanged. */
#ifndef GM168CLEAN_MATCH_INT_H
#define GM168CLEAN_MATCH_INT_H

#include "gm168clean.h"

typedef int gm_plist[31][2];

int gm_m_sv2(const int32_t A[6], int64_t hi, int64_t lo);                                     /* СВ2 §2.3 */
void gm_m_af3(const int64_t *x, const int64_t *y, const int64_t *X, const int64_t *Y, int32_t A[6]); /* АФ3 §2.4 */
void gm_m_inv(const int32_t A[6], int32_t R[6]);                                              /* ОБР §2.5 */
void gm_m_komp(const int32_t Av[6], const int32_t An[6], int32_t D[6]);                      /* КОМП §2.7 */
void gm_m_otbor(int n, const int *s1, const int *cu, const int *s2, const gm_mpoint *X, int wB, gm_plist out); /* §2.11 */
void gm_m_sogl(const gm_mview *P, const gm_mview *V, const int32_t A[6], int m, int mode, int *s, int *rel,
	       int *cov);                                                                     /* СОГЛ §2.15 */
int gm_m_ohv_omega(int Hd, int Wd, int hs, int ws, const int32_t A[6]);                       /* ОХВ §6.2, ω */
int gm_m_moz(const gm_mtpl *T, const uint8_t *roi, const int32_t Mc[6], int skip);           /* МОЗ §6.8.1 */

#endif
