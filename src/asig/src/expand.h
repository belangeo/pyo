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

/** @file expand.h
 * @brief Upward/downward envelope expansion with block-rate controls and lookahead.
 */
#ifndef ASIG_EXPAND_H
#define ASIG_EXPAND_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Expand the dynamic range of an audio signal.
 *
 * The Expand object will boost the volume of the input sound if it rises above the upper threshold. It
 * will also reduce the volume of the input sound if it falls below the lower threshold. This process
 * will "expand" the audio signal's dynamic range.
 *
 * Keep initialized state at a stable address and serialize processing, setters and destruction.
 * Scalars retain double precision until block processing narrows them to sample precision.
 *
 * Owned expander state with borrowed input and block-rate control streams.
 */
typedef struct
{
    asig_object base; /**< @brief Owned output, arithmetic and scheduling state. */
    const asig_stream *input; /**< @brief Borrowed audio input providing at least base.bufsize samples. */
    /** @brief Lower expansion threshold in dB; processing clamps to at least -120 and then against the upper threshold. */
    double downthresh;
    const asig_stream *downthresh_stream; /**< @brief Borrowed control; sample zero is read once per block. */
    double upthresh; /**< @brief Upper expansion threshold in dB; processing clamps positive values to zero. */
    const asig_stream *upthresh_stream; /**< @brief Borrowed control; sample zero is read once per block. */
    double ratio; /**< @brief Expansion ratio; zero, negative and nonfinite values retain legacy IEEE arithmetic. */
    const asig_stream *ratio_stream; /**< @brief Borrowed control; sample zero is read once per block. */
    double risetime; /**< @brief Follower rise time in seconds; processing substitutes 0.001 for nonpositive values. */
    const asig_stream *risetime_stream; /**< @brief Borrowed control; sample zero is read once per block. */
    double falltime; /**< @brief Follower fall time in seconds; processing substitutes 0.001 for nonpositive values. */
    const asig_stream *falltime_stream; /**< @brief Borrowed control; sample zero is read once per block. */
    int output_amp; /**< @brief Zero selects expanded audio; any nonzero value selects the raw gain. */
    asig_sample follow; /**< @brief Stateful envelope follower amplitude. */
    double lookahead; /**< @brief Configured lookahead in milliseconds, narrowed to sample precision. */
    long lh_delay; /**< @brief Truncated lookahead offset in samples; zero reads one whole ring behind. */
    long lh_size; /**< @brief Fixed ring length, rounded from 0.025 * base.sr. */
    long lh_in_count; /**< @brief Current ring write position, in samples. */
    asig_sample *lh_buffer; /**< @brief Owned zero-initialized lookahead ring with one padding sample. */
} asig_expand;

/** @brief Initialize inactive, unregistered state with zeroed output, envelope and lookahead history.
 * Defaults: lower threshold -60 dB, upper threshold -20 dB, ratio 2, rise 0.01 s, fall 0.1 s,
 * lookahead 0 ms, expanded audio output. Zero lookahead retains the legacy full-ring delay.
 * Destroy before reinitialization. Input/control owners and allocator context remain caller-owned.
 * @param self Fresh or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive rate in Hz yielding a nonempty ring with representable indices.
 * @param frames Positive processing block length in samples.
 * @param input Borrowed initialized audio stream with at least frames samples; keep alive while connected.
 * @param allocator Copied callbacks, or NULL for defaults; its context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid configuration, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_expand_init(
    asig_expand *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
);

/** @brief Initialize with a snapshot of the server's effective configuration without registration.
 * Defaults, ownership and failure behavior match the explicit initializer.
 * @param self Fresh or destroyed storage.
 * @param server Initialized server with valid effective rate and block length; borrowed only for this call.
 * @param input Borrowed initialized audio stream providing at least the effective block size in samples.
 * @param allocator Copied callbacks, or NULL for defaults; context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_expand_init_from_server(
    asig_expand *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/** @brief Unregister, free owned output/lookahead storage and zero state; repeated calls are safe.
 * @param self Initialized, zeroed or failed-initialization state; NULL is accepted. Disconnect consumers first.
 */
void asig_expand_destroy(asig_expand *self);

/** @brief Replace the borrowed audio input without resetting envelope or lookahead history.
 * @param self Initialized expander.
 * @param input Readable stream with at least base.bufsize samples disjoint from owned buffers; keep alive.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous input.
 */
asig_status asig_expand_set_input(asig_expand *self, const asig_stream *input);

/** @brief Set a scalar downthresh and disconnect its audio control without resetting history.
 * Lower expansion threshold in dB; processing clamps to at least -120 and then against the upper threshold. Stored in double precision; processing narrows once per block.
 * Nonfinite values retain legacy IEEE results rather than being rejected.
 * @param self Initialized expander.
 * @param value Control value in dB.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT if self is not initialized.
 */
asig_status asig_expand_set_downthresh(asig_expand *self, double value);

/** @brief Select a borrowed block-rate downthresh source without resetting history.
 * Processing reads only source sample zero; later samples in that block do not affect the control.
 * @param self Initialized expander.
 * @param source Readable stream with at least base.bufsize samples, or NULL to restore the stored scalar.
 * Keep a non-NULL descriptor and storage alive while connected. It must not alias owned sample buffers.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous selection.
 */
asig_status asig_expand_set_downthresh_stream(asig_expand *self, const asig_stream *source);

/** @brief Set a scalar upthresh and disconnect its audio control without resetting history.
 * Upper expansion threshold in dB; processing clamps positive values to zero. Stored in double precision; processing narrows once per block.
 * Nonfinite values retain legacy IEEE results rather than being rejected.
 * @param self Initialized expander.
 * @param value Control value in dB.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT if self is not initialized.
 */
asig_status asig_expand_set_upthresh(asig_expand *self, double value);

/** @brief Select a borrowed block-rate upthresh source without resetting history.
 * Processing reads only source sample zero; later samples in that block do not affect the control.
 * @param self Initialized expander.
 * @param source Readable stream with at least base.bufsize samples, or NULL to restore the stored scalar.
 * Keep a non-NULL descriptor and storage alive while connected. It must not alias owned sample buffers.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous selection.
 */
asig_status asig_expand_set_upthresh_stream(asig_expand *self, const asig_stream *source);

/** @brief Set a scalar ratio and disconnect its audio control without resetting history.
 * Expansion ratio; zero, negative and nonfinite values retain legacy IEEE arithmetic. Stored in double precision; processing narrows once per block.
 * Nonfinite values retain legacy IEEE results rather than being rejected.
 * @param self Initialized expander.
 * @param value Control value in dimensionless ratio units.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT if self is not initialized.
 */
asig_status asig_expand_set_ratio(asig_expand *self, double value);

/** @brief Select a borrowed block-rate ratio source without resetting history.
 * Processing reads only source sample zero; later samples in that block do not affect the control.
 * @param self Initialized expander.
 * @param source Readable stream with at least base.bufsize samples, or NULL to restore the stored scalar.
 * Keep a non-NULL descriptor and storage alive while connected. It must not alias owned sample buffers.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous selection.
 */
asig_status asig_expand_set_ratio_stream(asig_expand *self, const asig_stream *source);

/** @brief Set a scalar risetime and disconnect its audio control without resetting history.
 * Follower rise time in seconds; processing substitutes 0.001 for nonpositive values. Stored in double precision; processing narrows once per block.
 * Nonfinite values retain legacy IEEE results rather than being rejected.
 * @param self Initialized expander.
 * @param value Control value in seconds.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT if self is not initialized.
 */
asig_status asig_expand_set_risetime(asig_expand *self, double value);

/** @brief Select a borrowed block-rate risetime source without resetting history.
 * Processing reads only source sample zero; later samples in that block do not affect the control.
 * @param self Initialized expander.
 * @param source Readable stream with at least base.bufsize samples, or NULL to restore the stored scalar.
 * Keep a non-NULL descriptor and storage alive while connected. It must not alias owned sample buffers.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous selection.
 */
asig_status asig_expand_set_risetime_stream(asig_expand *self, const asig_stream *source);

/** @brief Set a scalar falltime and disconnect its audio control without resetting history.
 * Follower fall time in seconds; processing substitutes 0.001 for nonpositive values. Stored in double precision; processing narrows once per block.
 * Nonfinite values retain legacy IEEE results rather than being rejected.
 * @param self Initialized expander.
 * @param value Control value in seconds.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT if self is not initialized.
 */
asig_status asig_expand_set_falltime(asig_expand *self, double value);

/** @brief Select a borrowed block-rate falltime source without resetting history.
 * Processing reads only source sample zero; later samples in that block do not affect the control.
 * @param self Initialized expander.
 * @param source Readable stream with at least base.bufsize samples, or NULL to restore the stored scalar.
 * Keep a non-NULL descriptor and storage alive while connected. It must not alias owned sample buffers.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous selection.
 */
asig_status asig_expand_set_falltime_stream(asig_expand *self, const asig_stream *source);

/** @brief Set the lookahead offset without clearing or repositioning the existing ring.
 * Narrows milliseconds to sample precision, then truncates milliseconds * 0.001 * base.sr to long.
 * Zero delay preserves the legacy full-ring latency because reading occurs before the ring write.
 * @param self Initialized expander.
 * @param milliseconds Finite value whose sample-precision conversion lies in [0, 25]; the truncated
 * sample offset must fit the allocated ring. A tiny negative value rounding to negative zero is accepted.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT with previous delay preserved.
 */
asig_status asig_expand_set_lookahead(asig_expand *self, double milliseconds);

/** @brief Choose expanded audio or the raw expansion gain before shared arithmetic.
 * @param self Initialized expander.
 * @param enabled Any int is accepted; zero selects audio, nonzero selects gain. History is preserved.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT if self is not initialized.
 */
asig_status asig_expand_set_output_amp(asig_expand *self, int enabled);

/** @brief Generate exactly base.bufsize samples and apply shared arithmetic without allocation.
 * Reads each control once per block; input and control IEEE behavior follows the legacy expander.
 * Processing runs regardless of stream activity and advances envelope and ring history.
 * @param self Initialized expander with all borrowed sources alive. Serialize calls and state changes.
 */
void asig_expand_process(asig_expand *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_EXPAND_H
