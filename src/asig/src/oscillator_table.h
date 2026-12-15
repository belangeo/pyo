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

/** @file oscillator_table.h
 * @brief Fixed guarded sine and cosine samples used by oscillator processors.
 */
#ifndef ASIG_OSCILLATOR_TABLE_H
#define ASIG_OSCILLATOR_TABLE_H

#include "types.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Read-only 512-sample sine cycle plus a guard sample; static lifetime, selected sample precision. */
extern const asig_sample asig_oscillator_sine_table[513];

/** @brief Read-only 512-sample cosine cycle plus a guard sample; static lifetime, selected sample precision. */
extern const asig_sample asig_oscillator_cosine_table[513];

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_OSCILLATOR_TABLE_H
