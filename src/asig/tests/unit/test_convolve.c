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

/* A fixed input and controls render the same samples across block boundaries, with nonzero output. */
int main(void)
{
    test_signals signals, single;
    test_signals_init(&signals, 17);
    test_signals_init(&single, 1);
    asig_sample source_data[2049];
    for (int i = 0; i <= 2048; i++)
    {
        source_data[i] = .3 * sin(6.283185307179586 * i / 2048);
    }

    asig_table table;
    asig_table_init(&table, source_data, 2048, 8000);

    asig_convolve self, samplewise;
    assert(asig_convolve_init(&self, 8000, 17, &signals.source, &table, 64, NULL) == ASIG_OK);
    assert(asig_convolve_init(&samplewise, 8000, 1, &single.source, &table, 64, NULL) == ASIG_OK);
    double energy = 0;
    for (int block = 0; block < 128; block++)
    {
        for (int i = 0; i < 17; i++)
        {
            int time = block * 17 + i;
            signals.input[i] = .1 * sin(time * .137) + .05 * cos(time * .037);
            signals.control[i] = .25;
        }

        asig_convolve_process(&self);
        for (int i = 0; i < 17; i++)
        {
            single.input[0] = signals.input[i];
            single.control[0] = signals.control[i];
            asig_convolve_process(&samplewise);
            for (int channel = 0; channel < 1; channel++)
            {
                double actual = self.base.data[i];
                test_close(actual, samplewise.base.data[0]);
                energy += actual * actual;
            }
        }
    }

    assert(energy > 1e-8);
    /* A stateful effect retains delayed signal after its source becomes silent. */
    memset(signals.input, 0, sizeof(signals.input));
    double tail_energy = 0;
    for (int block = 0; block < 8; block++)
    {
        asig_convolve_process(&self);
        for (int i = 0; i < 17; i++)
        {
            double value = self.base.data[i];
            tail_energy += value * value;
        }
    }

    assert(tail_energy > 1e-10);
    asig_convolve_destroy(&self);
    asig_convolve_destroy(&samplewise);

    return 0;
}
