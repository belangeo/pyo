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

/* Bounds and interior values obey the documented range transformation. */
int main(void)
{
    test_signals signals;
    test_signals_init(&signals, 16);
    asig_wrap self;
    assert(asig_wrap_init(&self, 8000, 16, &signals.source, NULL) == ASIG_OK);
    assert(asig_wrap_set_min(&self, 0) == ASIG_OK);
    assert(asig_wrap_set_max(&self, 1) == ASIG_OK);
    for (int i = 0; i < 16; i++)
    {
        signals.input[i] = (asig_sample)i / 4 - 2;
    }

    asig_wrap_process(&self);
    for (int i = 0; i < 16; i++)
    {
        double x = signals.input[i];
        double expected = x - floor(x);
        test_close(self.base.data[i], expected);
    }

    asig_wrap_destroy(&self);

    return 0;
}
