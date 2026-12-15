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
 * @file table_write.h
 * @brief Scheduled table recording from audio-rate positions.
 */
#ifndef ASIG_TABLE_WRITE_H
#define ASIG_TABLE_WRITE_H

#include "object.h"
#include "server.h"
#include "table.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief TableWrite writes samples into a previously created table.
 *
 * See `NewTable` to create an empty table.
 *
 * TableWrite takes samples from its `input` stream and writes them at a normalized or raw position given
 * by the `pos` stream. Position must be an audio stream, ie. a audio signal. This object allows fast
 * recording of values coming from an X-Y pad into a table object.
 *
 * Initialize before use; do not copy or move. Table and source connections are borrowed
 * and must remain alive until disconnected or destruction. Hosts serialize all access.
 *
 * Single-channel table writer with owned processing state.
 */
typedef struct
{
    asig_object base; /**< Owned scheduling and output state. */
    asig_table *table; /**< Borrowed recording destination. */
    const asig_stream *input; /**< Borrowed input sample stream. */
    const asig_stream *pos; /**< Borrowed position stream. */
    int mode; /**< Zero for normalized position; otherwise sample positions. */
    int max_window; /**< Maximum interpolated distance in samples. */
    ptrdiff_t last_pos; /**< Previous valid destination, or -1 before the first write. */
    asig_sample last_value; /**< Previous input used for interpolation. */
    ptrdiff_t count; /**< Number of inputs accumulated at the current position. */
    asig_sample accum; /**< Sum of inputs at the current position. */
    asig_sample value_in_table; /**< Destination value before the current accumulation. */
} asig_table_write;

/**
 * @brief Initialize an inactive table processor.
 *
 * Writes no audible output and applies no output arithmetic. Defaults to normalized
 * position and a 1024-sample interpolation window; configure before starting.
 *
 * @param self Uninitialized or destroyed object storage.
 * @param sample_rate Finite positive processing sampling rate in Hz.
 * @param frames Positive block length in samples.
 * @param table Borrowed initialized table with positive size and a guard sample.
 * @param input Borrowed input stream with at least frames samples.
 * @param pos Borrowed position stream with at least frames samples.
 * @param allocator Allocator to copy, or NULL for standard allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_table_write_init(
    asig_table_write *self,
    double sample_rate,
    int frames,
    asig_table *table,
    const asig_stream *input,
    const asig_stream *pos,
    const asig_allocator *allocator
);

/**
 * @brief Initialize using the server's effective rate and block size.
 *
 * Does not register the stream; add base.stream to the server explicitly.
 *
 * @param self Uninitialized or destroyed object storage.
 * @param table Borrowed initialized table with positive size and a guard sample.
 * @param input Borrowed input stream with at least frames samples.
 * @param pos Borrowed position stream with at least frames samples.
 * @param allocator Allocator to copy, or NULL for standard allocation.
 * @param server Initialized native server; configuration is snapshotted.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_table_write_init_from_server(
    asig_table_write *self,
    const asig_server *server,
    asig_table *table,
    const asig_stream *input,
    const asig_stream *pos,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release all owned buffers.
 *
 * Disconnect all borrowers before destruction; NULL and zero-initialized storage are accepted.
 *
 * @param self Processor instance.
 */
void asig_table_write_destroy(asig_table_write *self);

/**
 * @brief Process exactly one block.
 *
 * The object must be initialized and every borrowed connection must be valid.
 * No allocation occurs. Updates destination samples in processing order; the guard is unchanged.
 * Nonfinite or out-of-range positions are ignored. A descriptor shrink discards
 * history if the previous write position no longer fits.
 *
 * @param self Processor instance.
 */
void asig_table_write_process(asig_table_write *self);

/**
 * @brief Start processing without output routing.
 *
 * Retains writing history when restarted.
 *
 * @param self Processor instance.
 */
void asig_table_write_play(asig_table_write *self);

/**
 * @brief Stop processing immediately.
 *
 * Retains writing history.
 *
 * @param self Processor instance.
 */
void asig_table_write_stop(asig_table_write *self);

/**
 * @brief Replace the borrowed table connection.
 *
 * Retains writing history when the previous position fits; otherwise discards it.
 * The host keeps the new owner alive
 * before releasing the previous owner; it serializes this change with processing.
 *
 * @param self Initialized processor.
 * @param table Live table with positive length, data, and a guard sample.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the connection unchanged.
 */
asig_status asig_table_write_set_table(asig_table_write *self, asig_table *table);

/**
 * @brief Replace the borrowed input stream.
 * @param self Initialized writer.
 * @param source Live stream containing at least base.bufsize samples per block.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_table_write_set_input(asig_table_write *self, const asig_stream *source);

/**
 * @brief Replace the borrowed position stream without resetting recording history.
 * @param self Initialized writer.
 * @param source Live stream containing at least base.bufsize samples per block.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_table_write_set_pos(asig_table_write *self, const asig_stream *source);

/**
 * @brief Select position units before starting the writer.
 * @param self Initialized writer.
 * @param mode Zero for normalized positions; any other value for sample positions.
 */
void asig_table_write_set_mode(asig_table_write *self, int mode);

/**
 * @brief Set the largest distance over which to interpolate writes.
 * @param self Initialized writer.
 * @param max_window Maximum distance in samples; smaller values suppress gap interpolation.
 */
void asig_table_write_set_max_window(asig_table_write *self, int max_window);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_TABLE_WRITE_H
