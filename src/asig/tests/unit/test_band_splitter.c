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

/* A tone near the middle analysis band has more energy there than in the outside bands. */
int main(void)
{
    test_signals signals;
    test_signals_init(&signals, 16);
    asig_band_splitter self;
    assert(asig_band_splitter_init(&self, 8000, 16, &signals.source, 3, 100, 3000, NULL) == ASIG_OK);
    double energy[3] = {0};
    for (int block = 0; block < 256; block++)
    {
        for (int i = 0; i < 16; i++)
        {
            signals.input[i] = .1 * sin(6.283185307179586 * 100 * pow(30, 1.0 / 3) * (block * 16 + i) / 8000);
        }

        asig_band_splitter_process(&self);
        if (block >= 128)
        {
            for (int band = 0; band < 3; band++)
            {
                for (int i = 0; i < 16; i++)
                {
                    double value = self.base.outputs[band].data[i];
                    energy[band] += value * value;
                }
            }
        }
    }

    assert(energy[1] > energy[0] * 2 && energy[1] > energy[2] * 2 && energy[1] > .01);
    asig_band_splitter_destroy(&self);

    return 0;
}
