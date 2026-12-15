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

/* Generated values obey the configured domain and vary over repeated updates. */
int main(void)
{
    uint32_t seed = 12345;
    asig_xnoise_midi self;
    assert(asig_xnoise_midi_init(&self, 8000, 16, &seed, NULL) == ASIG_OK);
    assert(asig_xnoise_midi_set_freq(&self, 8000, NULL) == ASIG_OK);
    assert(asig_xnoise_midi_set_range(&self, 60, 72) == ASIG_OK);
    assert(asig_xnoise_midi_set_type(&self, 0) == ASIG_OK);
    asig_xnoise_midi_process(&self);
    double minimum = 1e20, maximum = -1e20;
    for (int block = 0; block < 1024; block++)
    {
        asig_xnoise_midi_process(&self);
        for (int i = 0; i < 16; i++)
        {
            double value = self.base.data[i];
            assert(value >= 60 - 1e-6 && value <= 72 + 1e-6);
            assert(value == floor(value));
            minimum = fmin(minimum, value);
            maximum = fmax(maximum, value);
        }
    }

    assert(maximum - minimum > .1);
    asig_xnoise_midi_destroy(&self);

    return 0;
}
