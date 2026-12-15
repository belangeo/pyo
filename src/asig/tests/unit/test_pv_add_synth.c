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

#include "test_support.h"

/* A single steady spectral sinusoid synthesizes periodic, nonzero output at the expected frequency. */
int main(void)
{
    test_pv_frame input;
    test_pv_frame_init(&input, 1, 500);
    asig_pv_add_synth self;
    assert(asig_pv_add_synth_init(&self, 8000, 4, &input.stream, 8, 0, 1, NULL) == ASIG_OK);
    asig_sample previous_period[16] = {0};
    double energy = 0;
    for (int block = 0; block < 128; block++)
    {
        for (int i = 0; i < 4; i++)
        {
            input.count[i] = 8 + (block * 4 + i) % 8;
        }

        assert(asig_pv_add_synth_process(&self) == ASIG_OK);
        for (int i = 0; i < 4; i++)
        {
            int position = (block * 4 + i) % 16;
            double value = self.base.data[i];
            assert(isfinite(value));
            if (block >= 96)
            {
                test_close(value, previous_period[position]);
                energy += value * value;
            }

            previous_period[position] = value;
        }
    }

    assert(energy > .01);
    asig_pv_add_synth_destroy(&self);

    return 0;
}
