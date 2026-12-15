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

/* An alternate-output view copies its producer without advancing its chaotic state. */
int main(void)
{
    asig_chen_lee producer;
    assert(asig_chen_lee_init(&producer, 8000, 16, NULL) == ASIG_OK);
    asig_chen_lee_alt self;
    assert(asig_chen_lee_alt_init(&self, 8000, 16, &producer, NULL) == ASIG_OK);
    double energy = 0;
    for (int block = 0; block < 64; block++)
    {
        asig_chen_lee_process(&producer);
        asig_chen_lee_alt_process(&self);
        for (int i = 0; i < 16; i++)
        {
            test_close(self.output.base.data[i], producer.alt_stream.data[i]);
            energy += self.output.base.data[i] * self.output.base.data[i];
        }
    }

    assert(energy > 1e-8);
    asig_chen_lee_alt_destroy(&self);
    asig_chen_lee_destroy(&producer);

    return 0;
}
