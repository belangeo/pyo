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

#include "pad_synth_table.h"
#include "fft_kernel.h"
#include "table_internal.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

asig_status asig_pad_synth_table_init(
    asig_pad_synth_table *self,
    size_t size,
    double sampling_rate,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (size > INT_MAX || !asig_fft_size_is_valid((int)size))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_data_table_init(&self->storage, size, sampling_rate, &selected);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->basefreq = 440;
    self->spread = 1;
    self->bw = 50;
    self->bwscl = 1;
    self->nharms = 64;
    self->damp = .7;
    status = asig_pad_synth_table_set_size(self, size);
    if (status != ASIG_OK)
    {
        asig_pad_synth_table_destroy(self);
    }

    return status;
}

void asig_pad_synth_table_destroy(asig_pad_synth_table *self)
{
    if (!self)
    {
        return;
    }

    if (self->workspace)
    {
        self->storage.allocator.free(self->storage.allocator.context, self->workspace);
    }

    asig_data_table_destroy(&self->storage);
    memset(self, 0, sizeof(*self));
}

asig_status asig_pad_synth_table_set_size(asig_pad_synth_table *self, size_t size)
{
    if (!self || !self->storage.table.data || size > INT_MAX || !asig_fft_size_is_valid((int)size) ||
        size > SIZE_MAX / (2 * sizeof(asig_sample)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    size_t row = size / 8;
    if (!row)
    {
        row = 1;
    }

    asig_sample *workspace = self->storage.allocator.alloc(
        self->storage.allocator.context,
        (size + size / 2 + 4 * row) * sizeof(asig_sample)
    );
    if (!workspace)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    asig_status status = asig_data_table_resize(&self->storage, size);
    if (status != ASIG_OK)
    {
        self->storage.allocator.free(self->storage.allocator.context, workspace);

        return status;
    }

    self->storage.allocator.free(self->storage.allocator.context, self->workspace);
    self->workspace = workspace;
    self->amp = workspace;
    self->inframe = workspace + size / 2;
    for (int i = 0; i < 4; i++)
    {
        self->twiddle[i] = workspace + size / 2 + size + i * row;
    }

    return asig_fft_compute_twiddle(self->twiddle, (int)size);
}

asig_status asig_pad_synth_table_generate(asig_pad_synth_table *self)
{
    if (!self || !self->workspace || !isfinite(self->basefreq) || self->basefreq <= 0 ||
        !isfinite(self->spread) || !isfinite(self->bw) || self->bw <= 0 ||
        !isfinite(self->bwscl) || !isfinite(self->damp) || self->nharms < 1)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    ptrdiff_t i, hsize = ((ptrdiff_t)self->storage.table.size) / 2;
    int nh;
    asig_sample bfac, i2sr, bfonsr, nhspd, bwhz, bwi, fi, gain, absv, max, x, phase;
    asig_sample ifsize = 1.0 / (asig_sample)((ptrdiff_t)self->storage.table.size);
    asig_sample twopirndmax = ASIG_TWOPI / (asig_sample)RAND_MAX;

    for (i = 0; i < hsize; i++)
    {
        self->amp[i] = 0.0;
    }

    bfac = (ASIG_POW(2.0, self->bw / 1200.0) - 1.0) * self->basefreq;
    i2sr = 1.0 / (2.0 * self->storage.table.sampling_rate);
    bfonsr = self->basefreq / self->storage.table.sampling_rate;
    gain = self->damp;

    for (nh = 1; nh < self->nharms; nh++)
    {
        nhspd = ASIG_POW(nh, self->spread);
        bwhz = bfac *ASIG_POW(nhspd, self->bwscl);
        bwi = 1.0 / (bwhz *i2sr);
        fi = bfonsr * nhspd;

        for (i = 0; i < hsize; i++)
        {
            // harmonic profile.
            x = (i * ifsize - fi) * bwi;
            x *= x;

            if (x < 14.71280603)
            {
                self->amp[i] += ASIG_EXP(-x) * bwi * gain;
            }
        }

        gain *= self->damp;
    }

    phase = rand() * twopirndmax;
    self->inframe[0] = self->amp[0] *ASIG_COS(phase);
    self->inframe[hsize] = 0.0;

    for (i = 1; i < hsize; i++)
    {
        phase = rand() * twopirndmax;
        self->inframe[i] = self->amp[i] *ASIG_COS(phase);
        self->inframe[((ptrdiff_t)self->storage.table.size) - i] = self->amp[i] *ASIG_SIN(phase);
    }

    asig_fft_inverse(self->inframe, self->storage.table.data, ((ptrdiff_t)self->storage.table.size), self->twiddle);

    max = 0.0;

    for (i = 0; i < ((ptrdiff_t)self->storage.table.size); i++)
    {
        absv = ASIG_FABS(self->storage.table.data[i]);

        if (absv > max)
        {
            max = absv;
        }
    }

    if (max < 1e-5)
    {
        max = 1e-5;
    }

    max = 1.0 / (max * 1.4142);

    for (i = 0; i < ((ptrdiff_t)self->storage.table.size); i++)
    {
        self->storage.table.data[i] *= max;
    }

    self->storage.table.data[((ptrdiff_t)self->storage.table.size)] = self->storage.table.data[0];

    return ASIG_OK;
}
