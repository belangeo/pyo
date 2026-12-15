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

/** @file snd_table.h
 * @brief Soundfile-backed sample table and crossfade splicing.
 */
#ifndef ASIG_SND_TABLE_H
#define ASIG_SND_TABLE_H

#include "data_table.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Transfers data from a soundfile into a function table.
 *
 * Loads the selected soundfile channel into table storage. Hosts can create separate tables to load
 * multiple channels.
 *
 * Owns table storage and configuration; do not move or copy initialized objects.
 */
typedef struct
{
    asig_data_table storage; /**< Table descriptor and allocator. */
    asig_sample host_rate; /**< Creation-time host rate used for splice positions and fades. */
} asig_snd_table;

/**
 * @brief Allocate an empty one-second table at the host rate.
 * @param self Uninitialized or destroyed owner; initialization failure is safe to destroy.
 * @param sampling_rate Finite positive host rate in Hz; its sample-precision value must lie in [1,INT_MAX].
 * @param allocator Copied allocator or NULL for default; context must outlive self. May point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 * The initial descriptor rate truncates the sample-precision host rate to an integer Hz value.
 */
asig_status asig_snd_table_init(asig_snd_table *self, double sampling_rate, const asig_allocator *allocator);

/**
 * @brief Release owned samples after borrowers and exported buffers have disconnected.
 * @param self Initialized, zero-initialized or destroyed storage; NULL is accepted.
 */
void asig_snd_table_destroy(asig_snd_table *self);

/**
 * @brief Load a selected channel and bounded region of a soundfile, replacing the table atomically.
 * @param self Initialized owner without exports; serialize access with all borrowers.
 * @param path NUL-terminated UTF-8 path, consumed only during the call.
 * @param channel Zero-based channel index within the file.
 * @param start Finite start time in seconds; negative/out-of-range starts select zero.
 * @param stop Finite end time in seconds; nonpositive, out-of-range or stop<=start selects the file end.
 * @return ASIG_OK or argument, allocation, file-format, malformed-file or I/O error; failure preserves samples.
 * The descriptor rate becomes the file rate. No resampling is performed.
 */
asig_status asig_snd_table_load(
    asig_snd_table *self,
    const char *path,
    int channel,
    asig_sample start,
    asig_sample stop
);

/**
 * @brief Append, prepend or insert a file region with square-root crossfades and no resampling.
 * @param self Initialized owner without exports; serialize access with borrowers.
 * @param path NUL-terminated UTF-8 path, consumed during this call.
 * @param channel Zero-based file channel.
 * @param start Finite region start in seconds, with the same bounds policy as load.
 * @param stop Finite region end in seconds, with the same bounds policy as load.
 * @param crossfade Finite nonnegative fade duration in host-rate seconds, clamped to available samples.
 * @param position Finite insertion time in host-rate seconds; <=0 prepends and >=table duration appends.
 * @return ASIG_OK or argument, allocation, file-format, malformed-file or I/O error; failure preserves samples.
 * File I/O and allocation occur synchronously; call outside render callbacks. The descriptor rate becomes the file rate.
 */
asig_status asig_snd_table_insert(
    asig_snd_table *self,
    const char *path,
    int channel,
    asig_sample start,
    asig_sample stop,
    asig_sample crossfade,
    asig_sample position
);

/**
 * @brief Produce the table's legacy peak-envelope samples without allocating.
 * @param self Initialized owner with live storage.
 * @param output Writable array of count samples, disjoint from table storage.
 * @param count Positive envelope length no greater than the table size.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves output untouched.
 */
asig_status asig_snd_table_envelope(const asig_snd_table *self, asig_sample *output, size_t count);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_SND_TABLE_H
