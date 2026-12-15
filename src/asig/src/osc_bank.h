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

/** @file osc_bank.h
 * @brief Table oscillator bank with interpolated random frequency and amplitude modulation.
 */
#ifndef ASIG_OSC_BANK_H
#define ASIG_OSC_BANK_H

#include "object.h"
#include "server.h"
#include "table.h"
#include "random.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Any number of oscillators reading a waveform table.
 *
 * OscBank mixes the output of any number of oscillators. The frequencies of each oscillator is
 * controlled with two parameters, the base frequency `freq` and a coefficient of expansion `spread`.
 * Frequencies are computed with the following formula (`n` is the order of the partial):
 *
 * f_n = freq + freq * spread * n
 *
 * The frequencies and amplitudes can be modulated by two random generators with interpolation (each
 * partial have a different set of randoms).
 *
 * Keep initialized storage stable and serialize edits, rendering and shared RNG access. Borrowed owners
 * outlive their connections. The table includes one accessible guard sample. All seven controls sample
 * element zero once per block. Stop/play and table replacement retain phase and modulation history.
 * Scalar defaults are freq=100 Hz, spread=1, slope=0.9, frndf=arndf=1 Hz, frnda=arnda=0.
 * Frequency targets use freq + freq * spread * partial; gain starts at 1/stages and multiplies by slope.
 * Random target depths clamp to [0,1] only when picking new targets; amplitude mixing uses raw arnda.
 * Random rates are latched only on target changes; disabled generators retain their times and targets.
 * Nonfinite phases wrap to zero before lookup; nonfinite controls may still propagate into output/history.
 *
 * Owned oscillator bank borrowing a waveform, control streams and shared RNG word.
 */
typedef struct asig_osc_bank
{
    asig_object base; /**< Owned output, arithmetic, scheduling and configuration snapshot. */
    const asig_table *table; /**< Borrowed stable waveform descriptor with a guard sample. */
    uint32_t *random_state; /**< Borrowed shared word; NULL supplies zero words without draws. */
    double freq; /**< Base frequency in Hz; default 100, retained while a stream is connected. */
    const asig_stream *freq_stream; /**< Optional borrowed block; only its first sample is read. */
    double spread; /**< Partial frequency expansion factor; default 1, retained while a stream is connected. */
    const asig_stream *spread_stream; /**< Optional borrowed block; only its first sample is read. */
    double slope; /**< Per-partial amplitude multiplier; default .9, retained while a stream is connected. */
    const asig_stream *slope_stream; /**< Optional borrowed block; only its first sample is read. */
    double frndf; /**< Frequency-target update rate in Hz; default 1, retained while a stream is connected. */
    const asig_stream *frndf_stream; /**< Optional borrowed block; only its first sample is read. */
    double frnda; /**< Frequency deviation fraction; default 0, retained while a stream is connected. */
    const asig_stream *frnda_stream; /**< Optional borrowed block; only its first sample is read. */
    double arndf; /**< Amplitude-target update rate in Hz; default 1, retained while a stream is connected. */
    const asig_stream *arndf_stream; /**< Optional borrowed block; only its first sample is read. */
    double arnda; /**< Amplitude deviation fraction; default 0, retained while a stream is connected. */
    const asig_stream *arnda_stream; /**< Optional borrowed block; only its first sample is read. */
    int stages; /**< Positive partial count, fixed at initialization. */
    int fjit; /**< One enables jitter; other integers select evenly computed frequencies. */
    int last_fjit; /**< Last processed jitter setting. */
    asig_sample last_freq; /**< Last processed sample-precision base frequency. */
    asig_sample last_spread; /**< Last processed sample-precision expansion factor. */
    asig_sample amplitude; /**< Initial per-partial gain, 1/stages. */
    asig_sample ftime; /**< Frequency random interpolation time; initially one. */
    asig_sample finc; /**< Frequency interpolation increment per block. */
    asig_sample atime; /**< Amplitude random interpolation time; initially one. */
    asig_sample ainc; /**< Amplitude interpolation increment per block. */
    asig_sample *workspace; /**< Owned zero-initialized storage for eight stages-length arrays. */
    asig_sample *pointer_pos; /**< Per-partial table position in samples. */
    asig_sample *frequencies; /**< Per-partial base frequency in Hz. */
    asig_sample *f_old_values; /**< Previous frequency deviations in Hz. */
    asig_sample *f_values; /**< Current frequency targets in Hz. */
    asig_sample *f_diffs; /**< Frequency target differences in Hz. */
    asig_sample *a_old_values; /**< Previous amplitude random targets. */
    asig_sample *a_values; /**< Current amplitude random targets. */
    asig_sample *a_diffs; /**< Amplitude target differences. */
} asig_osc_bank;

/**
 * @brief Initialize an inactive, unregistered bank with zero phases and default controls, without RNG draws.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; output allocation must fit size_t.
 * @param table Borrowed nonempty waveform with size <= INT_MAX, valid storage and one accessible guard sample.
 * @param stages Positive partial count; eight sample arrays must fit size_t. Fixed for this bank's lifetime.
 * @param fjit One enables frequency jitter; other integers select unjittered frequencies.
 * @param random_state Borrowed initialized RNG word; owner outlives connection. NULL supplies zero words.
 * @param allocator Allocator callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure consumes no random words.
 */
asig_status asig_osc_bank_init(
    asig_osc_bank *self,
    double sample_rate,
    int frames,
    const asig_table *table,
    int stages,
    int fjit,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from an effective server snapshot without registration or random draws.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; subsequent configuration changes do not reconfigure self.
 * @param table Borrowed nonempty waveform with size <= INT_MAX and one accessible guard sample.
 * @param stages Positive fixed partial count; eight sample arrays must fit size_t.
 * @param fjit One enables frequency jitter; other integers select unjittered frequencies.
 * @param random_state Borrowed initialized RNG word; owner outlives connection. NULL supplies zero words.
 * @param allocator Allocator callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure consumes no random words.
 */
asig_status asig_osc_bank_init_from_server(
    asig_osc_bank *self,
    const asig_server *server,
    const asig_table *table,
    int stages,
    int fjit,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Render one block and apply arithmetic without allocation or host calls.
 * @param self Initialized bank with live providers. Invalidated table descriptors supply silence before
 * arithmetic and freeze oscillator/RNG history until valid again. Serialize shared RNG access.
 */
void asig_osc_bank_process(asig_osc_bank *self);

/**
 * @brief Unregister and release output/workspace; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_osc_bank_destroy(asig_osc_bank *self);

/**
 * @brief Replace the borrowed waveform descriptor without resetting phases or modulation state.
 * @param self Initialized bank.
 * @param table Borrowed nonempty waveform with size <= INT_MAX and one accessible guard sample; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the table connection unchanged.
 */
asig_status asig_osc_bank_set_table(asig_osc_bank *self, const asig_table *table);

/**
 * @brief Replace the borrowed shared random word without drawing or resetting history.
 * @param self Initialized bank.
 * @param random_state Borrowed initialized word; owner outlives connection. NULL supplies zero words without drawing.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the connection unchanged.
 */
asig_status asig_osc_bank_set_random_state(asig_osc_bank *self, uint32_t *random_state);

/**
 * @brief Change jitter; frequency recomputation occurs at the next render, retaining modulation targets.
 * @param self Initialized bank.
 * @param fjit One enables jitter, other integers disable it; a change to exactly zero also resets phases next render.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves settings unchanged. No immediate RNG draw occurs.
 */
asig_status asig_osc_bank_set_fjit(asig_osc_bank *self, int fjit);

/**
 * @brief Set base frequency in hz as a scalar or a block-sampled stream.
 * @param self Initialized bank.
 * @param value Base frequency in Hz; stored as double and converted to sample precision at rendering. Used only for NULL source.
 * @param source Optional borrowed readable stream with at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the scalar and source. No immediate RNG draw occurs.
 */
asig_status asig_osc_bank_set_freq(asig_osc_bank *self, double value, const asig_stream *source);

/**
 * @brief Set partial frequency expansion factor as a scalar or a block-sampled stream.
 * @param self Initialized bank.
 * @param value Partial frequency expansion factor; stored as double and converted to sample precision at rendering. Used only for NULL source.
 * @param source Optional borrowed readable stream with at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the scalar and source. No immediate RNG draw occurs.
 */
asig_status asig_osc_bank_set_spread(asig_osc_bank *self, double value, const asig_stream *source);

/**
 * @brief Set per-partial amplitude multiplier as a scalar or a block-sampled stream.
 * @param self Initialized bank.
 * @param value Per-partial amplitude multiplier; stored as double and converted to sample precision at rendering. Used only for NULL source.
 * @param source Optional borrowed readable stream with at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the scalar and source. No immediate RNG draw occurs.
 */
asig_status asig_osc_bank_set_slope(asig_osc_bank *self, double value, const asig_stream *source);

/**
 * @brief Set frequency-target update rate in hz as a scalar or a block-sampled stream.
 * @param self Initialized bank.
 * @param value Frequency-target update rate in Hz; stored as double and converted to sample precision at rendering. Used only for NULL source.
 * @param source Optional borrowed readable stream with at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the scalar and source. No immediate RNG draw occurs.
 */
asig_status asig_osc_bank_set_frndf(asig_osc_bank *self, double value, const asig_stream *source);

/**
 * @brief Set frequency deviation fraction as a scalar or a block-sampled stream.
 * @param self Initialized bank.
 * @param value Frequency deviation fraction; stored as double and converted to sample precision at rendering. Used only for NULL source.
 * @param source Optional borrowed readable stream with at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the scalar and source. No immediate RNG draw occurs.
 */
asig_status asig_osc_bank_set_frnda(asig_osc_bank *self, double value, const asig_stream *source);

/**
 * @brief Set amplitude-target update rate in hz as a scalar or a block-sampled stream.
 * @param self Initialized bank.
 * @param value Amplitude-target update rate in Hz; stored as double and converted to sample precision at rendering. Used only for NULL source.
 * @param source Optional borrowed readable stream with at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the scalar and source. No immediate RNG draw occurs.
 */
asig_status asig_osc_bank_set_arndf(asig_osc_bank *self, double value, const asig_stream *source);

/**
 * @brief Set amplitude deviation fraction as a scalar or a block-sampled stream.
 * @param self Initialized bank.
 * @param value Amplitude deviation fraction; stored as double and converted to sample precision at rendering. Used only for NULL source.
 * @param source Optional borrowed readable stream with at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the scalar and source. No immediate RNG draw occurs.
 */
asig_status asig_osc_bank_set_arnda(asig_osc_bank *self, double value, const asig_stream *source);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_OSC_BANK_H
