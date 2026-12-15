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

/** @file sum_osc.h
 * @brief SumOsc numerical processing and persistent state.
 */
#ifndef ASIG_SUM_OSC_H
#define ASIG_SUM_OSC_H

#include "object.h"
#include "server.h"
#include "table.h"
#include "interpolation.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Discrete summation formulae to produce complex spectra.
 *
 * This object implements a discrete summation formulae taken from the paper 'The synthesis of complex
 * audio spectra by means of discrete summation formulae' by James A. Moorer. The formulae used is of
 * this form:
 *
 * (sin(theta) - a * sin(theta - beta)) / (1 + a**2 - 2 * a * cos(beta))
 *
 * where 'theta' and 'beta' are periodic functions and 'a' is the modulation index, providing control
 * over the damping of the partials.
 *
 * The resulting sound is related to the family of modulation techniques but this formulae express
 * 'one-sided' spectra, useful to avoid aliasing from the negative frequencies.
 *
 * Initialize before use, keep storage stable and serialize all access. Borrowed owners outlive connections.
 * Stop/play retains numerical history unless the host explicitly resets it; initialization is unregistered.
 * Produces a sum-of-cosines waveform with sample-precision phases and a retained DC blocker.
 * Modulation index clips to [0,0.999]. Ratio and index are dimensionless; frequency is in Hz.
 *
 * Owned SumOsc with borrowed providers.
 */
typedef struct asig_sum_osc
{
    asig_object base; /**< Owned output, arithmetic, scheduling and configuration snapshot. */
    void (*process)(struct asig_sum_osc *self); /**< Cached generation kernel. */
    double freq; /**< Frequency in Hz; scalar default 100. */
    const asig_stream *freq_stream; /**< Optional borrowed audio control block. */
    double ratio; /**< Modulator/carrier frequency ratio; scalar default 0.5. */
    const asig_stream *ratio_stream; /**< Optional borrowed audio control block. */
    double index; /**< Modulation index; scalar default 0.5. */
    const asig_stream *index_stream; /**< Optional borrowed audio control block. */
    asig_sample theta; /**< Carrier phase in fixed sine-table samples. */
    asig_sample beta; /**< Modulator phase in fixed cosine-table samples. */
    asig_sample scale_factor; /**< Table-sample increment per Hz. */
    asig_sample xn1; /**< Previous DC-blocker input sample. */
    asig_sample yn1; /**< Previous DC-blocker output sample. */
} asig_sum_osc;

/**
 * @brief Initialize an inactive, unregistered SumOsc with default controls and initial history.
 * @param self Uninitialized or destroyed stable storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocations must fit size_t.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_sum_osc_init(asig_sum_osc *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Initialize from effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; subsequent configuration changes do not reconfigure self.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_sum_osc_init_from_server(
    asig_sum_osc *self,
    const asig_server *server,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation or host calls.
 * @param self Initialized object with live providers; serialize edits and processing. Applies configured arithmetic after generation.
 */
void asig_sum_osc_process(asig_sum_osc *self);

/**
 * @brief Unregister and release storage; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_sum_osc_destroy(asig_sum_osc *self);

/**
 * @brief Set frequency in hz as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value Frequency in Hz; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_sum_osc_set_freq(asig_sum_osc *self, double value, const asig_stream *source);

/**
 * @brief Set modulator/carrier frequency ratio as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value Modulator/carrier frequency ratio; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_sum_osc_set_ratio(asig_sum_osc *self, double value, const asig_stream *source);

/**
 * @brief Set modulation index as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value Modulation index; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_sum_osc_set_index(asig_sum_osc *self, double value, const asig_stream *source);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_SUM_OSC_H
