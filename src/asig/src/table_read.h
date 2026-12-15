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

/**
 * @file table_read.h
 * @brief Scheduled table playback with completion triggers.
 */
#ifndef ASIG_TABLE_READ_H
#define ASIG_TABLE_READ_H

#include "object.h"
#include "server.h"
#include "table.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Interpolate a table sample without modifying storage.
 * @param data Readable waveform including its guard sample.
 * @param index Logical sample index within the table.
 * @param fraction Fractional position after index, between zero and one.
 * @param size Positive logical table length.
 * @return Interpolated waveform value.
 */
typedef asig_sample (*asig_table_interp_fn)(asig_sample *data, ptrdiff_t index, asig_sample fraction, ptrdiff_t size);

/**
 * @brief Simple waveform table reader.
 *
 * Read sampled sound from a table, with optional looping mode.
 *
 * The host starts the playback; initialization does not start it.
 *
 * Initialize before use; do not copy or move. Table and source connections are borrowed
 * and must remain alive until disconnected or destruction. Hosts serialize all access.
 *
 * Single-channel table reader with owned processing state.
 */
typedef struct
{
    asig_object base; /**< Owned scheduling and output state. */
    const asig_table *table; /**< Borrowed waveform descriptor. */
    double freq; /**< Scalar frequency in cycles per second. */
    const asig_stream *freq_stream; /**< Borrowed frequency source, or NULL for scalar mode. */
    double pointer_pos; /**< Current fractional sample position. */
    asig_sample last_value; /**< Last waveform sample before output arithmetic. */
    asig_sample *triggers; /**< Owned completion/wrap trigger block. */
    int loop; /**< One enables looping; zero selects one-shot playback. */
    int go; /**< Nonzero while waveform playback is running. */
    int keep_last; /**< Nonzero holds the last sample after stopping. */
    int init; /**< Suppresses the initial reverse-playback wrap trigger. */
    int interp; /**< Interpolation mode, from one through four. */
    asig_table_interp_fn interpolate; /**< Cached interpolation function selected by the setter. */
} asig_table_read;

/**
 * @brief Initialize an inactive table processor.
 *
 * Reader defaults are 1 Hz, one-shot, linear interpolation, and no keep-last.
 *
 * @param self Uninitialized or destroyed object storage.
 * @param sample_rate Finite positive processing sampling rate in Hz.
 * @param frames Positive block length in samples.
 * @param table Borrowed initialized table with positive size and a guard sample.
 * @param allocator Allocator to copy, or NULL for standard allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_table_read_init(
    asig_table_read *self,
    double sample_rate,
    int frames,
    const asig_table *table,
    const asig_allocator *allocator
);

/**
 * @brief Initialize using the server's effective rate and block size.
 *
 * Does not register the stream; add base.stream to the server explicitly.
 *
 * @param self Uninitialized or destroyed object storage.
 * @param table Borrowed initialized table with positive size and a guard sample.
 * @param allocator Allocator to copy, or NULL for standard allocation.
 * @param server Initialized native server; configuration is snapshotted.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_table_read_init_from_server(
    asig_table_read *self,
    const asig_server *server,
    const asig_table *table,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release all owned buffers.
 *
 * Disconnect all borrowers before destruction; NULL and zero-initialized storage are accepted.
 *
 * @param self Processor instance.
 */
void asig_table_read_destroy(asig_table_read *self);

/**
 * @brief Process exactly one block.
 *
 * The object must be initialized and every borrowed connection must be valid.
 * No allocation occurs. Applies base output arithmetic and writes trigger samples.
 * Looping supports steps spanning multiple table lengths, with at most one trigger
 * per sample. Nonfinite frequency controls or overflowing increments hold position.
 *
 * @param self Processor instance.
 */
void asig_table_read_process(asig_table_read *self);

/**
 * @brief Start processing without output routing.
 *
 * Resets playback position and initial wrap state.
 *
 * @param self Processor instance.
 */
void asig_table_read_play(asig_table_read *self);

/**
 * @brief Stop processing immediately.
 *
 * Fills output with zero or the last sample according to keep_last.
 *
 * @param self Processor instance.
 */
void asig_table_read_stop(asig_table_read *self);

/**
 * @brief Replace the borrowed table connection.
 *
 * Retains playback position or writing history. The host keeps the new owner alive
 * before releasing the previous owner; it serializes this change with processing.
 *
 * @param self Initialized processor.
 * @param table Live table with positive length, data, and a guard sample.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the connection unchanged.
 */
asig_status asig_table_read_set_table(asig_table_read *self, const asig_table *table);

/**
 * @brief Select scalar playback frequency.
 *
 * @param self Initialized reader.
 * @param frequency Finite frequency in cycles per second; clears the frequency stream.
 */
void asig_table_read_set_freq(asig_table_read *self, double frequency);

/**
 * @brief Select audio-rate playback frequency.
 *
 * @param self Initialized reader.
 * @param source Borrowed frequency source with at least base.bufsize samples, or NULL for scalar mode.
 */
void asig_table_read_set_freq_stream(asig_table_read *self, const asig_stream *source);

/**
 * @brief Set playback looping.
 *
 * @param self Initialized reader.
 * @param loop Zero disables looping; one enables it.
 */
void asig_table_read_set_loop(asig_table_read *self, int loop);

/**
 * @brief Set stopped-output behavior.
 *
 * @param self Initialized reader.
 * @param keep_last Zero clears stopped output; nonzero holds the last waveform value.
 */
void asig_table_read_set_keep_last(asig_table_read *self, int keep_last);

/**
 * @brief Select the interpolation mode.
 *
 * @param self Initialized reader.
 * @param interpolation 0 selects linear; 1 none, 2 linear, 3 cosine, 4 cubic.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current mode.
 */
asig_status asig_table_read_set_interp(asig_table_read *self, int interpolation);

/**
 * @brief Reset position to sample zero without starting playback.
 *
 * @param self Initialized reader.
 */
void asig_table_read_reset(asig_table_read *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_TABLE_READ_H
