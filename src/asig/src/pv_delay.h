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

/** @file pv_delay.h
 * @brief PVDelay native phase-vocoder processor.
 */
#ifndef ASIG_PV_DELAY_H
#define ASIG_PV_DELAY_H

#include "pv_object.h"
#include "object.h"
#include "table.h"
#include "random.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Spectral delays.
 *
 * PVDelay applies different delay times and feedbacks for each bin of a phase vocoder analysis. Delay
 * times and feedbacks are specified with tables.
 *
 * Do not move initialized storage. Keep all connected providers and their descriptors alive until
 * disconnection; hosts serialize edits and rendering. Processing allocates nothing and invokes no host code.
 * Call prepare_input outside processing when upstream dimensions change. Same-dimension replacement
 * retains history; changed dimensions reset it. Register each scheduling stream once in graph order.
 *
 * PVDelay with borrowed sources and owned prepared workspace.
 */
typedef struct asig_pv_delay
{
    asig_pv_object base; /**< Owned output, configuration and scheduler. */
    const asig_pv_stream *input; /**< Borrowed first spectral source. */
    const asig_table *deltable; /**< Borrowed guarded live table. */
    const asig_table *feedtable; /**< Borrowed guarded live table. */
    int size; /**< Prepared FFT length in samples. */
    int olaps; /**< Prepared overlap row count. */
    int hsize; /**< Prepared number of spectral bins (size/2). */
    int hopsize; /**< Prepared hop length in samples. */
    int overcount; /**< Next overlap row to process. */
    asig_sample maxdelay; /**< Maximum delay storage duration in seconds, at sample precision. */
    int num_frames; /**< Prepared number of stored spectral frames. */
    int framecount; /**< Recording or delay ring cursor in spectral frames. */
    asig_sample **magn_buf; /**< Row views of owned spectral recording/delay magnitude history. */
    asig_sample **freq_buf; /**< Row views of owned spectral recording/delay frequency history in Hz. */
    int mode; /**< Prepared table scaling or playback distribution mode. */
    int update; /**< Nonzero when a control edit requires workspace reset. */
    asig_sample *workspace; /**< Owned contiguous algorithm workspace, or NULL when none is needed. */
    asig_sample **history_rows; /**< Owned pointer rows into recording/delay workspace. */
    void (*process_kernel)(struct asig_pv_delay *self); /**< Cached scalar/audio kernel. */
} asig_pv_delay;

/**
 * @brief Initialize inactive unregistered output and prepare algorithm workspace.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples.
 * @param input Borrowed live PV source with matching effective rate/block size; its owner outlives the connection.
 * @param deltable Borrowed nonempty guarded table; data and descriptor remain live until disconnected.
 * @param feedtable Borrowed nonempty guarded table; data and descriptor remain live until disconnected.
 * @param maxdelay Finite positive storage duration in seconds; must round to at least one hop and fit allocation/index limits.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_pv_delay_init(
    asig_pv_delay *self,
    double sample_rate,
    int frames,
    const asig_pv_stream *input,
    const asig_table *deltable,
    const asig_table *feedtable,
    double maxdelay,
    const asig_allocator *allocator
);

/**
 * @brief Initialize with the effective server configuration, without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param server Initialized server whose effective rate and block size are copied.
 * @param input Borrowed live PV source with matching effective rate/block size; its owner outlives the connection.
 * @param deltable Borrowed nonempty guarded table; data and descriptor remain live until disconnected.
 * @param feedtable Borrowed nonempty guarded table; data and descriptor remain live until disconnected.
 * @param maxdelay Finite positive storage duration in seconds; must round to at least one hop and fit allocation/index limits.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_pv_delay_init_from_server(
    asig_pv_delay *self,
    const asig_server *server,
    const asig_pv_stream *input,
    const asig_table *deltable,
    const asig_table *feedtable,
    double maxdelay,
    const asig_allocator *allocator
);

/**
 * @brief Prepare changed dimensions outside rendering; same dimensions preserve history unless a reset is pending.
 * Allocation failure preserves owned buffers. Failure while following the currently connected source
 * suppresses its output block; explicit replacement with an invalid new source preserves the connection.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param input Borrowed live PV source with matching effective rate/block size; its owner outlives the connection.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves owned allocations and follows the invalidity rule above.
 */
asig_status asig_pv_delay_prepare_input(asig_pv_delay *self, const asig_pv_stream *input);

/**
 * @brief Process prepared frames without allocation or host calls; malformed/unprepared input suppresses output.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure invalidates the spectral block without freeing workspace.
 */
asig_status asig_pv_delay_process(asig_pv_delay *self);

/**
 * @brief Unregister and release owned output/workspace after downstream consumers disconnect.
 * @param self Initialized, zeroed or destroyed storage; NULL/repeated calls are accepted.
 */
void asig_pv_delay_destroy(asig_pv_delay *self);

/**
 * @brief Replace a borrowed live table without resetting spectral history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param table Nonempty descriptor with a readable guard at data[size], retained by the host until disconnection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_pv_delay_set_deltable(asig_pv_delay *self, const asig_table *table);

/**
 * @brief Replace a borrowed live table without resetting spectral history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param table Nonempty descriptor with a readable guard at data[size], retained by the host until disconnection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_pv_delay_set_feedtable(asig_pv_delay *self, const asig_table *table);

/**
 * @brief Select the algorithm variant without reallocating.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value Gate: zero normal, nonzero inverse. Table effects: zero direct, nonzero scaled. Loops: distribution 0–6, otherwise linear.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_pv_delay_set_mode(asig_pv_delay *self, int value);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_PV_DELAY_H
