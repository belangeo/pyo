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
 * @file compress.h
 * @brief Soft-knee compressor with envelope following and lookahead delay.
 */
#ifndef ASIG_COMPRESS_H
#define ASIG_COMPRESS_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Forward declaration of the compressor processor. */
typedef struct asig_compress asig_compress;

/**
 * @brief Reduces the dynamic range of an audio signal.
 *
 * Compress reduces the volume of loud sounds or amplifies quiet sounds by narrowing or compressing an
 * audio signal's dynamic range.
 *
 * Do not copy or move initialized instances. Hosts serialize processing, edits, and destruction.
 * Keep connected stream owners alive until disconnection. Use the common base API for output arithmetic
 * and scheduling. Processing allocates no memory.
 *
 * Owned compressor state and lookahead ring, borrowing input and control streams.
 */
struct asig_compress
{
    asig_object base; /**< Owned stream, output, arithmetic, and fixed processing configuration. */
    const asig_stream *input; /**< Borrowed input of at least base.bufsize readable samples. */
    double thresh; /**< Threshold in dB; default -20. Retained in double precision until processing. */
    const asig_stream *thresh_stream; /**< Borrowed block-rate control; NULL selects the scalar. */
    double ratio; /**< Compression ratio; default 2. Retained in double precision until processing. */
    const asig_stream *ratio_stream; /**< Borrowed block-rate control; NULL selects the scalar. */
    double risetime; /**< Envelope attack time in seconds; default 0.01. Retained in double precision until processing. */
    const asig_stream *risetime_stream; /**< Borrowed block-rate control; NULL selects the scalar. */
    double falltime; /**< Envelope release time in seconds; default 0.1. Retained in double precision until processing. */
    const asig_stream *falltime_stream; /**< Borrowed block-rate control; NULL selects the scalar. */
    int output_amp; /**< Zero outputs delayed compressed audio; any nonzero value outputs the gain factor. */
    asig_sample follow; /**< Held envelope follower amplitude. */
    asig_sample knee; /**< Sample-precision knee softness in [0, 1]. */
    long lh_delay; /**< Configured lookahead delay in samples, truncated from narrowed milliseconds. */
    long lh_size; /**< Positive rounded 25 ms ring length in samples. */
    long lh_in_count; /**< Current write position in the lookahead ring. */
    asig_sample *lh_buffer; /**< Owned zero-initialized ring with lh_size + 1 allocated samples. */
    void (*kernel)(asig_compress *self); /**< Cached dispatch for the sixteen scalar/audio control modes. */
};

/**
 * @brief Initialize an inactive, unregistered compressor with zero history and unit arithmetic.
 *
 * Defaults are threshold -20 dB, ratio 2, attack 0.01 s, release 0.1 s, knee 0, lookahead 0 ms,
 * and compressed audio output. Scalars narrow to sample precision once per block; connected controls
 * use sample zero. Nonpositive attack/release times process as 0.001 s. Threshold plus the knee adjustment
 * is capped at 0 dB. Other controls retain their C floating-point semantics, including nonfinite results.
 *
 * The ring reads before writing. A zero-sample configured delay therefore emits the previous ring cycle,
 * rather than current input. Stopping clears the output through the base API and retains filter/ring history.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz producing a nonempty rounded 25 ms ring.
 * @param frames Positive processing block length in samples.
 * @param input Borrowed initialized readable stream of at least frames samples; keep its owner alive.
 * @param allocator Callbacks to copy, or NULL for standard allocation; context must outlive the object.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_compress_init(
    asig_compress *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from a snapshot of effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server whose effective rate and block length are copied.
 * @param input Borrowed initialized readable stream matching the effective block length.
 * @param allocator Callbacks to copy, or NULL for standard allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_compress_init_from_server(
    asig_compress *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Generate a complete compressed-audio or gain block and apply common arithmetic without allocating.
 * @param self Initialized processor with live borrowed sources; direct calls ignore scheduling activity.
 */
void asig_compress_process(asig_compress *self);

/**
 * @brief Replace the borrowed input without changing envelope or ring history.
 * @param self Initialized processor.
 * @param input Initialized readable stream of at least base.bufsize samples, kept alive while connected;
 *     storage must not overlap the output.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid connections preserve state.
 */
asig_status asig_compress_set_input(asig_compress *self, const asig_stream *input);

/**
 * @brief Unregister and free owned output and ring storage; consumers must disconnect first.
 * @param self Initialized, zero-initialized, or failed-initialization state; NULL is accepted.
 */
void asig_compress_destroy(asig_compress *self);

/**
 * @brief Set scalar thresh and disconnect its audio control without resetting history.
 * @param self Initialized processor.
 * @param value Threshold in dB, adjusted by up to +3 dB by knee softness and then capped at 0 dB. Nonfinite values retain C floating-point semantics.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for NULL self; failure preserves state.
 */
asig_status asig_compress_set_thresh(asig_compress *self, double value);

/**
 * @brief Control thresh using sample zero of each block, without resetting history.
 * @param self Initialized processor.
 * @param source Borrowed initialized stream of at least base.bufsize samples, kept alive while connected;
 *     storage must not overlap the output. NULL restores the retained scalar.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid streams preserve the current control and dispatch.
 */
asig_status asig_compress_set_thresh_stream(asig_compress *self, const asig_stream *source);

/**
 * @brief Set scalar ratio and disconnect its audio control without resetting history.
 * @param self Initialized processor.
 * @param value Compression ratio; processing uses its reciprocal without clamping, including for zero. Nonfinite values retain C floating-point semantics.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for NULL self; failure preserves state.
 */
asig_status asig_compress_set_ratio(asig_compress *self, double value);

/**
 * @brief Control ratio using sample zero of each block, without resetting history.
 * @param self Initialized processor.
 * @param source Borrowed initialized stream of at least base.bufsize samples, kept alive while connected;
 *     storage must not overlap the output. NULL restores the retained scalar.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid streams preserve the current control and dispatch.
 */
asig_status asig_compress_set_ratio_stream(asig_compress *self, const asig_stream *source);

/**
 * @brief Set scalar risetime and disconnect its audio control without resetting history.
 * @param self Initialized processor.
 * @param value Envelope attack time in seconds; nonpositive values process as 0.001 s. Nonfinite values retain C floating-point semantics.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for NULL self; failure preserves state.
 */
asig_status asig_compress_set_risetime(asig_compress *self, double value);

/**
 * @brief Control risetime using sample zero of each block, without resetting history.
 * @param self Initialized processor.
 * @param source Borrowed initialized stream of at least base.bufsize samples, kept alive while connected;
 *     storage must not overlap the output. NULL restores the retained scalar.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid streams preserve the current control and dispatch.
 */
asig_status asig_compress_set_risetime_stream(asig_compress *self, const asig_stream *source);

/**
 * @brief Set scalar falltime and disconnect its audio control without resetting history.
 * @param self Initialized processor.
 * @param value Envelope release time in seconds; nonpositive values process as 0.001 s. Nonfinite values retain C floating-point semantics.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for NULL self; failure preserves state.
 */
asig_status asig_compress_set_falltime(asig_compress *self, double value);

/**
 * @brief Control falltime using sample zero of each block, without resetting history.
 * @param self Initialized processor.
 * @param source Borrowed initialized stream of at least base.bufsize samples, kept alive while connected;
 *     storage must not overlap the output. NULL restores the retained scalar.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid streams preserve the current control and dispatch.
 */
asig_status asig_compress_set_falltime_stream(asig_compress *self, const asig_stream *source);

/**
 * @brief Change lookahead delay without clearing the ring or resetting its write position.
 * @param self Initialized processor.
 * @param milliseconds Finite milliseconds which, after sample-precision narrowing, must be in [0, 25].
 *     Delay truncates narrowed milliseconds * 0.001 * sample_rate toward zero. A zero-sample delay retains
 *     a full ring cycle of latency because processing reads before writing.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT for nonfinite/out-of-range values or unrepresentable delays;
 *     failure preserves the previous delay.
 */
asig_status asig_compress_set_lookahead(asig_compress *self, double milliseconds);

/**
 * @brief Change knee softness without resetting envelope or delay history.
 * @param self Initialized processor.
 * @param value Knee softness, narrowed to sample precision and accepted only in [0, 1]; 0 is hard and 1 soft.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; nonfinite/out-of-range values preserve the previous knee.
 */
asig_status asig_compress_set_knee(asig_compress *self, double value);

/**
 * @brief Select audio or gain output without resetting state.
 * @param self Initialized processor.
 * @param value Zero selects delayed compressed audio; any nonzero value selects the clipped gain factor.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for NULL self; failure preserves state.
 */
asig_status asig_compress_set_output_amp(asig_compress *self, int value);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_COMPRESS_H
