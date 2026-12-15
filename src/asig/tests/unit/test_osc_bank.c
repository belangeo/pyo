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

/* A one-partial oscillator bank emits a periodic, nonzero waveform at the configured frequency. */
int main(void)
{
    asig_sample values[65];
    for (int i = 0; i <= 64; i++)
    {
        values[i] = sin(6.283185307179586 * i / 64);
    }

    asig_table table;
    asig_table_init(&table, values, 64, 8000);
    uint32_t seed = 12345;
    asig_osc_bank self;
    assert(asig_osc_bank_init(&self, 8000, 16, &table, 1, 0, &seed, NULL) == ASIG_OK);
    assert(asig_osc_bank_set_freq(&self, 1000, NULL) == ASIG_OK);
    double energy = 0;
    for (int block = 0; block < 16; block++)
    {
        asig_osc_bank_process(&self);
        for (int i = 0; i < 8; i++)
        {
            test_close(self.base.data[i], self.base.data[i + 8]);
            energy += self.base.data[i] * self.base.data[i];
        }
    }

    assert(energy > .01);
    asig_osc_bank_destroy(&self);

    return 0;
}
