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

/** @file chen_lee_alt.h
 * @brief ChenLeeAlt numerical processing and persistent state.
 */
#ifndef ASIG_CHEN_LEE_ALT_H
#define ASIG_CHEN_LEE_ALT_H

#include "object.h"
#include "server.h"
#include "table.h"
#include "interpolation.h"
#include "output.h"
#include "chen_lee.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Provides the alternate chaotic signal output of asig_chen_lee.
 *
 * See asig_chen_lee for the signal generation or processing behavior.
 *
 * Initialize before use, keep storage stable and serialize all access. Borrowed owners outlive connections.
 * Stop/play retains numerical history unless the host explicitly resets it; initialization is unregistered.
 * Copies the producer alternate block without advancing it. Initialize with a producer at the same
 * effective rate and block length. The producer and its descriptor outlive this view; arithmetic and
 * scheduling are independent from main output, and a stopped producer leaves its last raw block available.
 *
 * Owned ChenLeeAlt with borrowed providers.
 */
typedef struct asig_chen_lee_alt
{
    asig_output output; /**< Owned scheduled arithmetic copy of the producer raw block. */
    const asig_chen_lee *producer; /**< Borrowed producer; owner outlives self. */
} asig_chen_lee_alt;

/**
 * @brief Initialize an inactive, unregistered ChenLeeAlt with default controls and initial history.
 * @param self Uninitialized or destroyed stable storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocations must fit size_t.
 * @param producer Borrowed initialized producer with matching rate/block size; owner outlives this view.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_chen_lee_alt_init(
    asig_chen_lee_alt *self,
    double sample_rate,
    int frames,
    const asig_chen_lee *producer,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; subsequent configuration changes do not reconfigure self.
 * @param producer Borrowed initialized producer with matching rate/block size; owner outlives this view.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_chen_lee_alt_init_from_server(
    asig_chen_lee_alt *self,
    const asig_server *server,
    const asig_chen_lee *producer,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation or host calls.
 * @param self Initialized object with live providers; serialize edits and processing. Copies raw producer output without advancing its state.
 */
void asig_chen_lee_alt_process(asig_chen_lee_alt *self);

/**
 * @brief Unregister and release storage; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_chen_lee_alt_destroy(asig_chen_lee_alt *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_CHEN_LEE_ALT_H
