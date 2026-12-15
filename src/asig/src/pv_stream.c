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

#include "pv_stream.h"

int asig_pv_stream_size_is_valid(int frames, int size, int overlaps)
{
    return frames > 0 && size >= 8 && asig_fft_size_is_valid(size) && overlaps > 0 &&
        overlaps <= size && (overlaps & (overlaps - 1)) == 0 &&
        (size_t)size <= SIZE_MAX / sizeof(asig_sample) / 10 &&
        (size_t)overlaps <= SIZE_MAX / sizeof(asig_sample *) / 2 &&
        (size_t)overlaps <= SIZE_MAX / sizeof(asig_sample) / 2 / (size_t)(size / 2) &&
        (size_t)frames <= SIZE_MAX / sizeof(int);
}

int asig_pv_stream_is_valid(const asig_pv_stream *self, double sample_rate, int frames)
{
    if (!self || !self->valid || !asig_sample_rate_is_valid(sample_rate) || self->sr != sample_rate ||
        self->bufsize != frames || !asig_pv_stream_size_is_valid(frames, self->size, self->overlaps) ||
        !self->magn || !self->freq || !self->count)
    {
        return 0;
    }

    for (int row = 0; row < self->overlaps; row++)
    {
        if (!self->magn[row] || !self->freq[row])
        {
            return 0;
        }
    }

    int latency = self->size - self->size / self->overlaps;
    for (int i = 0; i < frames; i++)
    {
        if (self->count[i] < latency || self->count[i] >= self->size)
        {
            return 0;
        }
    }

    return 1;
}
