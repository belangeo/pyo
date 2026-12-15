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

/** @file input_fader.h
 * @brief Two-slot audio source switching with sample-by-sample crossfades.
 */
#ifndef ASIG_INPUT_FADER_H
#define ASIG_INPUT_FADER_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Audio streams crossfader.
 *
 * Keep initialized storage stable and serialize processing, edits and destruction. Source owners
 * outlive their connections, including the inactive slot. Replacements alternate slots; an interrupted
 * fade starts from the previous target source. Stop/play preserves progress. Output has no arithmetic
 * stage. Rate and block length are fixed at initialization; input streams supply at least that length.
 *
 * Owned crossfader borrowing up to two source streams.
 */
typedef struct asig_input_fader
{
    asig_object base; /**< Owned output, stream, scheduling and fixed configuration. */
    const asig_stream *inputs[2]; /**< Borrowed slots; the second is initially disconnected. */
    asig_sample fade_time; /**< Most recently selected duration in seconds, initially 0.05. */
    int switcher; /**< Target slot, initially zero; alternates on set_input. */
    double current_time; /**< Elapsed fade time in seconds. */
    double sample_to_sec; /**< Fixed seconds per processed sample. */
    void (*process)(struct asig_input_fader *self); /**< Cached copy or directional fade kernel. */
} asig_input_fader;

/**
 * @brief Initialize an inactive, unregistered crossfader copying the first input directly.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive output block length in samples; allocation products must fit size_t.
 * @param input Borrowed readable stream with at least frames samples; owner outlives connection.
 * @param allocator Callbacks to copy, or NULL for defaults; context outlives self. The descriptor may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_input_fader_init(
    asig_input_fader *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering the crossfader.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure self.
 * @param input Borrowed readable stream of at least the effective block length; owner outlives connection.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_input_fader_init_from_server(
    asig_input_fader *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Render one complete block using the cached kernel without allocation or host callbacks.
 * @param self Initialized crossfader with live providers; serialize processing with source edits.
 */
void asig_input_fader_process(asig_input_fader *self);

/**
 * @brief Replace the next target slot and restart its directional fade from elapsed time zero.
 * @param self Initialized crossfader; the previous target becomes the starting source.
 * @param input Borrowed readable stream with at least base.bufsize samples; owner outlives connection.
 * @param fade_time Duration in seconds at sample precision. Zero uses 0.0001 seconds. Positive values
 *     ramp the target gain as sqrt(elapsed/duration), with complementary starting gain. Negative values
 *     and NaN select the target immediately; positive infinity retains the starting source. Other
 *     nonzero durations are not clamped. Both slot connections remain borrowed until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves slots, duration, kernel and progress.
 */
asig_status asig_input_fader_set_input(asig_input_fader *self, const asig_stream *input, asig_sample fade_time);

/**
 * @brief Replace a specific source slot without restarting the fade or changing its direction.
 * @param self Initialized crossfader.
 * @param slot Zero for the first source or one for the second source.
 * @param input Borrowed readable stream with at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection and all processing state.
 */
asig_status asig_input_fader_set_source(asig_input_fader *self, int slot, const asig_stream *input);

/**
 * @brief Unregister and release owned output; borrowed source streams remain unchanged.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_input_fader_destroy(asig_input_fader *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_INPUT_FADER_H
