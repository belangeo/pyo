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

/* Zero drive and zero smoothing are identity; driven transfer is odd and bounded. */
int main(void)
{
    test_signals signals;
    test_signals_init(&signals, 16);
    asig_disto self;
    assert(asig_disto_init(&self, 8000, 16, &signals.source, NULL) == ASIG_OK);
    assert(asig_disto_set_drive(&self, 0) == ASIG_OK);
    assert(asig_disto_set_slope(&self, 0) == ASIG_OK);
    for (int i = 0; i < 16; i++)
    {
        signals.input[i] = (asig_sample)i / 8 - 1;
    }

    asig_disto_process(&self);
    for (int i = 0; i < 16; i++)
    {
        test_close(self.base.data[i], signals.input[i]);
    }

    assert(asig_disto_set_drive(&self, .75) == ASIG_OK);
    signals.input[0] = -.5;
    signals.input[1] = .5;
    signals.input[2] = 1;
    asig_disto_process(&self);
    test_close(self.base.data[0], -self.base.data[1]);
    test_close(self.base.data[2], 1);
    assert(self.base.data[1] > .5 && self.base.data[1] < 1);
    asig_disto_destroy(&self);

    return 0;
}
