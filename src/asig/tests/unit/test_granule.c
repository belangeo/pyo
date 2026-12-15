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
    asig_sample source_data[2049], envelope_data[65];
    for (int i = 0; i <= 2048; i++)
    {
        source_data[i] = .3 * sin(6.283185307179586 * i / 2048);
    }

    for (int i = 0; i <= 64; i++)
    {
        envelope_data[i] = 1;
    }

    asig_table table, env;
    asig_table_init(&table, source_data, 2048, 8000);
    asig_table_init(&env, envelope_data, 64, 8000);

    uint32_t seed = 12345, single_seed = 12345;
    asig_granule self, samplewise;
    assert(asig_granule_init(&self, 8000, 17, &table, &env, &seed, NULL) == ASIG_OK);
    assert(asig_granule_init(&samplewise, 8000, 1, &table, &env, &single_seed, NULL) == ASIG_OK);
    double energy = 0;
    for (int block = 0; block < 128; block++)
    {
        asig_granule_process(&self);
        for (int i = 0; i < 17; i++)
        {
            asig_granule_process(&samplewise);
            for (int channel = 0; channel < 1; channel++)
            {
                double actual = self.base.data[i];
                test_close(actual, samplewise.base.data[0]);
                energy += actual * actual;
            }
        }
    }

    assert(energy > 1e-8);
    /* Stopping grain arrivals eventually leaves exact silence after every grain expires. */
    assert(asig_granule_set_dens(&self, 0, NULL) == ASIG_OK);
    for (int block = 0; block < 512; block++)
    {
        asig_granule_process(&self);
    }

    test_constant(self.base.data, 17, 0);
    asig_granule_destroy(&self);
    asig_granule_destroy(&samplewise);

    return 0;
}
