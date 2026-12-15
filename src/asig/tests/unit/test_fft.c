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

/* The DFT of a constant is DC-only and the bin output wraps at the transform length. */
int main(void)
{
    test_signals signals;
    test_signals_init(&signals, 64);
    for (int i = 0; i < 64; i++)
    {
        signals.input[i] = 1;
    }

    asig_fft self;
    assert(asig_fft_init(&self, 8000, 64, &signals.source, 16, 0, 0, NULL) == ASIG_OK);
    asig_fft_process(&self);
    asig_fft_process(&self);
    for (int i = 0; i < 64; i++)
    {
        test_close(self.base.outputs[0].data[i], i % 16 == 0 ? 1 : 0);
        test_close(self.base.outputs[1].data[i], 0);
        test_close(self.base.outputs[2].data[i], i % 16);
    }

    asig_fft_destroy(&self);

    return 0;
}
