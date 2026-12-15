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

#include "hrtf_data.h"

#include <math.h>
#include <string.h>

/* Fixed half-circle measurement counts from -40 through 90 degrees elevation. */
static const int row_counts[14] = {29, 31, 37, 37, 37, 37, 37, 31, 29, 23, 19, 13, 7, 1};

/* Azimuth steps in degrees for the fourteen elevation rows. */
static const asig_sample row_steps[14] = {6.5, 6, 5, 5, 5, 5, 5, 6, 6.5, 8.185, 10, 15, 30, 0};

/* Sample-precision spectral magnitude and phase conversion. */
#ifdef ASIG_USE_DOUBLE
#define HRTF_SQRT sqrt
#define HRTF_ATAN2 atan2
#else
#define HRTF_SQRT sqrtf
#define HRTF_ATAN2 atan2f
#endif // ASIG_USE_DOUBLE

int asig_hrtf_data_row_count(int row)
{
    return row >= 0 && row < 14 ? row_counts[row] : 0;
}

int asig_hrtf_data_length_is_valid(int length)
{
    size_t directions = 0;
    for (int row = 0; row < 14; row++)
    {
        directions += (size_t)row_counts[row] * 2 - 1;
    }

    return length >= 8 && asig_fft_size_is_valid(length) &&
        (size_t)length <= SIZE_MAX / sizeof(asig_sample) / 4 / directions;
}

asig_status asig_hrtf_data_init(
    asig_hrtf_data *self,
    int length,
    const asig_sample *left,
    const asig_sample *right,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!left || !right || !asig_allocator_is_valid(&selected) || !asig_hrtf_data_length_is_valid(length))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->allocator = selected;
    self->length = length;
    memcpy(self->hrtf_diff, row_steps, sizeof(row_steps));
    memcpy(self->files_per_folder, row_counts, sizeof(row_counts));
    size_t directions = 0;
    for (int row = 0; row < 14; row++)
    {
        directions += (size_t)row_counts[row] * 2 - 1;
    }

    self->pointers = selected.alloc(selected.context, directions * 6 * sizeof(asig_sample *));
    self->storage = selected.alloc(selected.context, directions * (size_t)length * 4 * sizeof(asig_sample));
    asig_sample *workspace = selected.alloc(selected.context, (size_t)length * 2 * sizeof(asig_sample));
    if (!self->pointers || !self->storage || !workspace)
    {
        if (workspace)
        {
            selected.free(selected.context, workspace);
        }

        asig_hrtf_data_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    size_t pointer_offset = 0, sample_offset = 0, input_offset = 0;
    for (int row = 0; row < 14; row++)
    {
        int measured = row_counts[row], count = measured * 2 - 1;
        asig_sample ***groups[6] = {
            &self->hrtf_left[row], &self->hrtf_right[row], &self->mag_left[row],
            &self->ang_left[row], &self->mag_right[row], &self->ang_right[row]
        };
        for (int group = 0; group < 6; group++)
        {
            *groups[group] = self->pointers + pointer_offset;
            pointer_offset += (size_t)count;
            for (int direction = 0; direction < count; direction++)
            {
                (*groups[group])[direction] = self->storage + sample_offset;
                sample_offset += (size_t)(group < 2 ? length : length / 2);
            }
        }

        for (int direction = 0; direction < measured; direction++)
        {
            memcpy(self->hrtf_left[row][direction], left + input_offset, (size_t)length * sizeof(asig_sample));
            memcpy(self->hrtf_right[row][direction], right + input_offset, (size_t)length * sizeof(asig_sample));
            input_offset += (size_t)length;
        }

        for (int direction = 0; direction < measured - 1; direction++)
        {
            memcpy(
                self->hrtf_left[row][measured + direction],
                self->hrtf_right[row][measured - 2 - direction],
                (size_t)length * sizeof(asig_sample)
            );
            memcpy(
                self->hrtf_right[row][measured + direction],
                self->hrtf_left[row][measured - 2 - direction],
                (size_t)length * sizeof(asig_sample)
            );
        }
    }

    asig_sample *twiddle[4];
    int n8 = length / 8, hsize = length / 2;
    for (int i = 0; i < 4; i++)
    {
        twiddle[i] = workspace + length + i * n8;
    }

    asig_fft_compute_twiddle(twiddle, length);
    for (int row = 0; row < 14; row++)
    {
        for (int direction = 0; direction < row_counts[row] * 2 - 1; direction++)
        {
            for (int ear = 0; ear < 2; ear++)
            {
                asig_sample *impulse = ear ? self->hrtf_right[row][direction] : self->hrtf_left[row][direction];
                asig_sample *magnitude = ear ? self->mag_right[row][direction] : self->mag_left[row][direction];
                asig_sample *phase = ear ? self->ang_right[row][direction] : self->ang_left[row][direction];
                asig_fft_forward(impulse, workspace, length, twiddle);
                for (int bin = 0; bin < hsize; bin++)
                {
                    asig_sample re = workspace[bin];
                    asig_sample im = bin == 0 ? 0 : workspace[length - bin];
                    asig_sample ma = HRTF_SQRT(re * re + im * im);
                    asig_sample ph = HRTF_ATAN2(im, re);
                    while (ph > 3.14159265358979323846)
                    {
                        ph -= 6.283185307179586476925286766559;
                    }

                    while (ph < -3.14159265358979323846)
                    {
                        ph += 6.283185307179586476925286766559;
                    }

                    magnitude[bin] = ma;
                    phase[bin] = ph;
                }
            }
        }
    }

    selected.free(selected.context, workspace);

    return ASIG_OK;
}

void asig_hrtf_data_destroy(asig_hrtf_data *self)
{
    if (!self)
    {
        return;
    }

    if (self->pointers)
    {
        self->allocator.free(self->allocator.context, self->pointers);
    }

    if (self->storage)
    {
        self->allocator.free(self->allocator.context, self->storage);
    }

    memset(self, 0, sizeof(*self));
}
