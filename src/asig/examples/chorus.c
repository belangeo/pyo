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

#include "asig.h"

#include <math.h>
#include <stdio.h>

int main(void)
{
    asig_sine sine = {0};
    asig_chorus chorus = {0};
    double energy = 0;
    int block, i;
    if (asig_sine_init(&sine, 48000, 64, NULL) != ASIG_OK)
        return 1;
    if (asig_chorus_init(&chorus, 48000, 64, asig_sine_get_stream(&sine), NULL) != ASIG_OK)
    {
        asig_sine_destroy(&sine);
        return 1;
    }

    asig_sine_set_freq(&sine, 440);
    asig_sine_set_mul(&sine, .1);
    for (block = 0; block < 750; ++block)
    {
        asig_sine_process(&sine);
        asig_chorus_process(&chorus);
        for (i = 0; i < 64; ++i)
        {
            double value = asig_chorus_get_data(&chorus)[i];
            energy += value * value;
        }
    }

    asig_chorus_destroy(&chorus);
    asig_sine_destroy(&sine);
    printf("Rendered 48000 samples; energy %.9g\n", energy);
    return !isfinite(energy) || energy <= 0;
}
