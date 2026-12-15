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

/* Unity numerator and denominator coefficients make the audio-rate biquad an exact identity. */
int main(void)
{
    test_signals signals;
    test_signals_init(&signals, 16);
    asig_sample zeros[16] = {0};
    asig_stream zero;
    asig_stream_init(&zero, 16, zeros, NULL, NULL);
    for (int i = 0; i < 16; i++)
    {
        signals.input[i] = (asig_sample)i / 8 - 1;
        signals.control[i] = 1;
    }

    asig_biquada self;
    assert(asig_biquada_init(
        &self,
        8000,
        16,
        &signals.source,
        &signals.parameter,
        &zero,
        &zero,
        &signals.parameter,
        &zero,
        &zero,
        NULL
    ) == ASIG_OK);
    asig_biquada_process(&self);
    for (int i = 0; i < 16; i++)
    {
        test_close(self.base.data[i], signals.input[i]);
    }

    asig_biquada_destroy(&self);

    return 0;
}
