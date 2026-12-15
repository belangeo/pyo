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

/* Opposite lateral source directions redistribute energy between the ears. */
int main(void)
{
    double balance[2];
    for (int direction = 0; direction < 2; direction++)
    {
        test_signals signals;
        test_signals_init(&signals, 16);
        asig_binaural self;
        assert(asig_binaural_init(&self, 48000, 16, &signals.source, NULL) == ASIG_OK);
        assert(asig_binaural_set_azi(&self, direction ? 270 : 90, NULL) == ASIG_OK);
        double left_energy = 0, right_energy = 0;
        for (int block = 0; block < 256; block++)
        {
            for (int i = 0; i < 16; i++)
            {
                signals.input[i] = .1 * sin((block * 16 + i) * .137);
            }

            asig_binaural_process(&self);
            for (int i = 0; i < 16; i++)
            {
                double left = self.base.outputs[0].data[i];
                double right = self.base.outputs[1].data[i];
                assert(isfinite(left) && isfinite(right));
                left_energy += left * left;
                right_energy += right * right;
            }
        }

        assert(left_energy > .01 && right_energy > .01);
        balance[direction] = left_energy / right_energy;
        asig_binaural_destroy(&self);
    }

    assert(balance[0] / balance[1] > 2 || balance[1] / balance[0] > 2);

    return 0;
}
