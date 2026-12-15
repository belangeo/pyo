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

/* Only rising threshold crossings emit events when the rising mode is selected. */
int main(void)
{
    test_signals signals;
    test_signals_init(&signals, 16);
    signals.input[2] = signals.input[3] = signals.input[8] = .75;
    asig_thresh self;
    assert(asig_thresh_init(&self, 8000, 16, NULL) == ASIG_OK);
    assert(asig_thresh_set_input(&self, 0, &signals.source) == ASIG_OK);
    assert(asig_thresh_set_threshold(&self, .5, NULL) == ASIG_OK);
    asig_thresh_process(&self);
    for (int i = 0; i < 16; i++)
    {
        test_close(self.base.data[i], i == 2 || i == 8 ? 1 : 0);
    }

    asig_thresh_destroy(&self);

    return 0;
}
