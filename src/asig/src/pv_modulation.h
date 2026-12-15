/*
 * SPDX-License-Identifier: ISC
 *
 * Copyright (c) 2026 Olivier Belanger
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

/** @file pv_modulation.h
 * @brief Deterministic guarded spectral modulation waveform filling.
 */
#ifndef ASIG_PV_MODULATION_H
#define ASIG_PV_MODULATION_H

#include "random.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Fill a guarded unipolar modulation waveform without allocation.
 * @param table Writable array of 8193 samples; index 8192 repeats index zero.
 * @param shape Sine 0, descending ramp 1, ascending ramp 2, square 3, triangle 4, random walks 5/6, random uniform 7; other values use zero.
 * @param random_state Optional borrowed RNG state for shapes 5–7; NULL supplies zero-valued draws. Serialize access; these shapes consume 8192 samples.
 */
void asig_pv_modulation_fill(asig_sample *table, int shape, uint32_t *random_state);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_PV_MODULATION_H
