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

/* A four-sample moving average has four equal impulse taps and unity DC gain. */
int main(void)
{
    test_signals signals;
    test_signals_init(&signals, 16);
    asig_average self;
    assert(asig_average_init(&self, 8000, 16, &signals.source, 4, NULL) == ASIG_OK);
    /* Complete startup with silence before measuring the steady-state FIR impulse. */
    asig_average_process(&self);
    signals.input[0] = 1;
    asig_average_process(&self);
    for (int i = 0; i < 16; i++)
    {
        test_close(self.base.data[i], i < 4 ? .25 : 0);
        signals.input[i] = 1;
    }

    asig_average_process(&self);
    asig_average_process(&self);
    test_constant(self.base.data, 16, 1);
    assert(asig_average_set_size(&self, 1) == ASIG_OK);
    for (int i = 0; i < 16; i++)
    {
        signals.input[i] = i % 2 ? 1 : -1;
    }

    asig_average_process(&self);
    for (int i = 0; i < 16; i++)
    {
        test_close(self.base.data[i], signals.input[i]);
    }

    asig_average_destroy(&self);

    return 0;
}
