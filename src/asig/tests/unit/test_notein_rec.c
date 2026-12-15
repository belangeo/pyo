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

/* Note recording stores changes rather than repeated identical samples. */
int main(void)
{
    test_signals signals;
    test_signals_init(&signals, 16);
    for (int i = 0; i < 16; i++)
    {
        signals.input[i] = i < 8 ? 60 : 64;
        signals.control[i] = .75;
    }

    asig_notein_rec self;
    assert(asig_notein_rec_init(&self, 8000, 16, &signals.source, &signals.parameter, NULL) == ASIG_OK);
    assert(asig_notein_rec_prepare(&self) == ASIG_OK);
    asig_notein_rec_process(&self);
    assert(self.count == 2);
    test_close(self.events[0].pitch, 60);
    test_close(self.events[1].pitch, 64);
    test_close(self.events[1].seconds, 8.0 / 8000);
    asig_notein_rec_destroy(&self);

    return 0;
}
