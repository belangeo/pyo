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

/** @file phaser.h
 * @brief Phaser native filtering and persistent history.
 */
#ifndef ASIG_PHASER_H
#define ASIG_PHASER_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Multi-stages second-order phase shifter allpass filters.
 *
 * Phaser implements `num` number of second-order allpass filters.
 *
 * Initialize before use, keep storage at a stable address, and serialize all access.
 * Borrowed source owners must remain alive until disconnected. Use base for scheduling and arithmetic.
 *
 * Owned Phaser state with borrowed sources and cached dispatch.
 */
typedef struct asig_phaser
{
    asig_object base; /**< Owned output, arithmetic, stream and fixed configuration. */
    void (*process)(struct asig_phaser *self); /**< Cached processing kernel. */
    const asig_stream *input; /**< Borrowed readable audio source; owner outlives connection. */
    double freq; /**< Frequency in Hz; scalar default 1000.0. */
    const asig_stream *freq_stream; /**< Optional borrowed control source. */
    double spread; /**< Frequency expansion factor; scalar default 1.0. */
    const asig_stream *spread_stream; /**< Optional borrowed control source. */
    double q; /**< Resonance/Q factor; scalar default 10.0. */
    const asig_stream *q_stream; /**< Optional borrowed control source. */
    double feedback; /**< Feedback coefficient; scalar default 0.0. */
    const asig_stream *feedback_stream; /**< Optional borrowed control source. */
    int stages; /**< Persistent filter state. */
    asig_sample half_sr; /**< Persistent filter state. */
    asig_sample minus_pi_on_sr; /**< Persistent filter state. */
    asig_sample two_pi_on_sr; /**< Persistent filter state. */
    asig_sample norm_arr_pos; /**< Persistent filter state. */
    asig_sample tmp; /**< Persistent filter state. */
    asig_sample *y1; /**< Owned workspace. */
    asig_sample *y2; /**< Owned workspace. */
    asig_sample *alpha; /**< Owned workspace. */
    asig_sample *beta; /**< Owned workspace. */
    asig_sample *storage; /**< Owned contiguous workspace allocation. */
} asig_phaser;

/**
 * @brief Initialize an inactive, unregistered Phaser with zero history and unit output arithmetic.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive rate in Hz.
 * @param frames Positive block size in samples.
 * @param input Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param stages Allpass stage count, 1 through 512.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_phaser_init(
    asig_phaser *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int stages,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering a stream.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure this object.
 * @param input Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param stages Allpass stage count, 1 through 512.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_phaser_init_from_server(
    asig_phaser *self,
    const asig_server *server,
    const asig_stream *input,
    int stages,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and free owned storage; disconnect consumers first.
 * @param self Initialized, zeroed, or destroyed storage; NULL is accepted.
 */
void asig_phaser_destroy(asig_phaser *self);

/**
 * @brief Process one block and apply cached output arithmetic without allocation.
 * @param self Initialized processor with live borrowed sources; serialize processing and edits.
 */
void asig_phaser_process(asig_phaser *self);

/**
 * @brief Replace the borrowed input connection without resetting history.
 * @param self Initialized processor.
 * @param input Readable stream of at least base.bufsize samples; owner must outlive the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_phaser_set_input(asig_phaser *self, const asig_stream *input);

/**
 * @brief Set a scalar or borrowed audio control without resetting history.
 * @param self Initialized processor.
 * @param value Frequency in Hz. Used when source is NULL; processing retains the filter equations and clamps.
 * @param source Optional readable stream of at least base.bufsize samples; owner outlives the connection. Audio values are read for every sample.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_phaser_set_freq(asig_phaser *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or borrowed audio control without resetting history.
 * @param self Initialized processor.
 * @param value Frequency expansion factor. Used when source is NULL; processing retains the filter equations and clamps.
 * @param source Optional readable stream of at least base.bufsize samples; owner outlives the connection. Audio values are read for every sample.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_phaser_set_spread(asig_phaser *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or borrowed audio control without resetting history.
 * @param self Initialized processor.
 * @param value Resonance/Q factor. Used when source is NULL; processing retains the filter equations and clamps.
 * @param source Optional readable stream of at least base.bufsize samples; owner outlives the connection. Audio values are read for every sample.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_phaser_set_q(asig_phaser *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or borrowed audio control without resetting history.
 * @param self Initialized processor.
 * @param value Feedback coefficient. Used when source is NULL; processing retains the filter equations and clamps.
 * @param source Optional readable stream of at least base.bufsize samples; owner outlives the connection. Audio values are read for every sample.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_phaser_set_feedback(asig_phaser *self, double value, const asig_stream *source);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_PHASER_H
