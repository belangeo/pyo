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

/* Seeded noise has nonzero energy and the expected white or low-frequency spectral character. */
int main(void)
{
    uint32_t seed = 12345;
    asig_noise self;
    assert(asig_noise_init(&self, 8000, 16, &seed, 12345, NULL) == ASIG_OK);
    double energy = 0, differences = 0, previous = 0;
    for (int block = 0; block < 1024; block++)
    {
        asig_noise_process(&self);
        for (int i = 0; i < 16; i++)
        {
            double value = self.base.data[i];
            assert(isfinite(value) && fabs(value) < 1.1);
            energy += value * value;
            differences += (value - previous) * (value - previous);
            previous = value;
        }
    }

    assert(energy > 1);
    assert(differences / energy > 1.5 && differences / energy < 2.5);
    asig_noise_destroy(&self);

    return 0;
}
