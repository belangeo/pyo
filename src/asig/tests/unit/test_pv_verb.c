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

/* A spectral impulse leaves a decaying tail while retaining the sinusoid frequency. */
int main(void)
{
    test_pv_frame input;
    test_pv_frame_init(&input, 1, 500);
    asig_pv_verb self;
    assert(asig_pv_verb_init(&self, 8000, 4, &input.stream, NULL) == ASIG_OK);
    asig_pv_verb_set_revtime(&self, .1, NULL);
    assert(asig_pv_verb_process(&self) == ASIG_OK);
    double first = self.base.pv.magn[0][1];
    for (int row = 0; row < 2; row++)
    {
        input.magnitude[row][1] = 0;
    }

    assert(asig_pv_verb_process(&self) == ASIG_OK);
    assert(asig_pv_verb_process(&self) == ASIG_OK);
    assert(self.base.pv.magn[0][1] > 0 && self.base.pv.magn[0][1] < first);
    for (int block = 0; block < 2000; block++)
    {
        assert(asig_pv_verb_process(&self) == ASIG_OK);
    }

    assert(self.base.pv.magn[0][1] < first * .01);
    asig_pv_verb_destroy(&self);

    return 0;
}
