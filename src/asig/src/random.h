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

/** @file random.h
 * @brief Explicit-state 32-bit random words and sample-precision uniform conversion.
 */
#ifndef ASIG_RANDOM_H
#define ASIG_RANDOM_H

#include "types.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Advance a 32-bit linear congruential state with wrapping arithmetic and modulus UINT32_MAX.
 * @param state Borrowed initialized state word, or NULL. Serialize access when shared by processors.
 * @return Next word, stored in state; zero for NULL without mutation. Values are below UINT32_MAX.
 */
uint32_t asig_random_next(uint32_t *state);

/**
 * @brief Advance the supplied state once and convert its word to sample precision before division.
 * @param state Borrowed initialized state word, or NULL. Keep shared state alive while connected.
 * @return Uniform sample in [0,1], with the rounded endpoint possible in float builds; zero for NULL.
 */
asig_sample asig_random_uniform(uint32_t *state);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_RANDOM_H
