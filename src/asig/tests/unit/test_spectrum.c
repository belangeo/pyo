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

/* A DC source peaks in the first bin and has no distant-bin energy. */
int main(void)
{
    test_signals signals;
    test_signals_init(&signals, 64);
    for (int i = 0; i < 64; i++)
    {
        signals.input[i] = 1;
    }

    asig_spectrum self;
    assert(asig_spectrum_init(&self, 8000, 64, &signals.source, 32, 0, NULL) == ASIG_OK);
    for (int block = 0; block < 8; block++)
    {
        asig_spectrum_process(&self);
    }

    assert(self.magnitude[0] > .1);
    for (int bin = 1; bin < 16; bin++)
    {
        assert(self.magnitude[bin] <= self.magnitude[0]);
        if (bin > 3)
        {
            test_close(self.magnitude[bin], 0);
        }
    }

    asig_spectrum_destroy(&self);

    return 0;
}
