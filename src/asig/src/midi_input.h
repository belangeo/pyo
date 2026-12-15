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

/** @file midi_input.h
 * @brief Borrowed MIDI block publication, message decoding and timestamp-to-sample conversion.
 */
#ifndef ASIG_MIDI_INPUT_H
#define ASIG_MIDI_INPUT_H

#include "types.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Packed short MIDI bytes and a host timestamp; storage is owned by the publishing host. */
typedef struct
{
    long message; /**< Status in low byte, first data byte in bits 8..15, second in bits 16..23. */
    long timestamp; /**< Milliseconds or a sample offset, according to the publishing input descriptor. */
} asig_midi_message;

/**
 * @brief Publishes a block of MIDI events to MIDI processors.
 *
 * Serialize publication with processing. Events and every capacity slot must contain initialized messages
 * and remain readable for the callback/block; count selects active events. Inactive initialized slots retain
 * their timestamps for the note allocator's per-voice all-notes-off policy. No ownership is transferred.
 *
 * Stable borrowed block descriptor updated by a host before MIDI consumers process it.
 */
typedef struct
{
    const asig_midi_message *events; /**< Borrowed initialized capacity-element storage, or NULL for zero capacity. */
    size_t count; /**< Active event count, no greater than capacity or INT_MAX. */
    size_t capacity; /**< Number of initialized readable message slots. */
    long timestamp_offset; /**< Host clock origin in milliseconds for millisecond timestamps. */
    unsigned long elapsed_samples; /**< Host elapsed sample count at the current block start. */
    int sample_offsets; /**< Nonzero selects direct sample offsets; zero selects millisecond timestamps. */
} asig_midi_input;

/**
 * @brief Receive a decoded controller event in serialized producer order.
 * @param object Borrowed callback owner, kept alive through processing.
 * @param number Controller number, decoded from the complete data byte.
 * @param value Controller value, decoded from the complete data byte.
 * @param channel One-based MIDI channel from 1 through 16.
 */
typedef void (*asig_midi_ctl_fn)(void *object, int number, int value, int channel);

/**
 * @brief Receive raw decoded bytes in serialized producer order.
 * @param object Borrowed callback owner, kept alive through processing.
 * @param status Complete low status byte, including system messages.
 * @param first Complete first data byte.
 * @param second Complete second data byte.
 */
typedef void (*asig_midi_raw_fn)(void *object, int status, int first, int second);

/**
 * @brief Validate a borrowed input descriptor without allocation.
 * @param self Descriptor to inspect, or NULL.
 * @return One for a valid descriptor, zero otherwise.
 */
int asig_midi_input_is_valid(const asig_midi_input *self);

/**
 * @brief Convert and clamp a timestamp to a sample position using fixed consumer configuration.
 * @param self Initialized published input descriptor.
 * @param timestamp Timestamp in the descriptor-selected milliseconds or samples.
 * @param sample_rate Finite positive consumer rate in Hz.
 * @param frames Positive consumer block length in samples.
 * @return Index from zero through frames - 1; zero for invalid configuration. Arithmetic overflow saturates before conversion.
 */
int asig_midi_input_position(const asig_midi_input *self, long timestamp, double sample_rate, int frames);

/**
 * @brief Decode the low status byte without allocation.
 * @param message Packed message; unused upper bits are ignored.
 * @return Decoded byte from zero through 255.
 */
int asig_midi_status(long message);

/**
 * @brief Decode the first data byte without allocation.
 * @param message Packed message; unused upper bits are ignored.
 * @return Decoded byte from zero through 255.
 */
int asig_midi_data1(long message);

/**
 * @brief Decode the second data byte without allocation.
 * @param message Packed message; unused upper bits are ignored.
 * @return Decoded byte from zero through 255.
 */
int asig_midi_data2(long message);

/**
 * @brief Pack three bytes using defined unsigned shifts.
 * @param status Status integer, masked to its low byte.
 * @param first First data integer, masked to its low byte.
 * @param second Second data integer, masked to its low byte.
 * @return Packed short message in the low 24 bits.
 */
long asig_midi_pack(int status, int first, int second);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_MIDI_INPUT_H
