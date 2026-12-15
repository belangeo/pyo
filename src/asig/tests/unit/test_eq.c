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

/* Passband, stopband or unity gain follows the documented filter role. */
int main(void)
{
    const double frequencies[3] = {100, 1000, 3000};
    double gain[3];
    for (int tone = 0; tone < 3; tone++)
    {
        test_signals signals;
        test_signals_init(&signals, 16);
        asig_eq self;
        assert(asig_eq_init(&self, 8000, 16, &signals.source, 0, NULL) == ASIG_OK);
        assert(asig_eq_set_freq(&self, 1000, NULL) == ASIG_OK);
        assert(asig_eq_set_boost(&self, 0, NULL) == ASIG_OK);
        double input_energy = 0, output_energy = 0;
        for (int block = 0; block < 640; block++)
        {
            for (int i = 0; i < 16; i++)
            {
                signals.input[i] = .1 * sin(6.283185307179586 * frequencies[tone] * (block * 16 + i) / 8000);
            }

            asig_eq_process(&self);
            if (block >= 128)
            {
                for (int i = 0; i < 16; i++)
                {
                    input_energy += signals.input[i] * signals.input[i];
                    output_energy += self.base.data[i] * self.base.data[i];
                }
            }
        }

        gain[tone] = sqrt(output_energy / input_energy);
        asig_eq_destroy(&self);
    }

    assert(fabs(gain[0] - 1) < .02 && fabs(gain[1] - 1) < .02 && fabs(gain[2] - 1) < .02);

    return 0;
}
