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

/* A ramp table is read at exact positions with documented index or playback units. */
int main(void)
{
    asig_sample values[9];
    for (int i = 0; i <= 8; i++)
    {
        values[i] = i % 8;
    }

    asig_table table;
    asig_table_init(&table, values, 8, 8000);
    test_signals signals;
    test_signals_init(&signals, 16);
    for (int i = 0; i < 16; i++)
    {
        signals.input[i] = (i % 3) / 2.0 - .5;
    }

    asig_lookup self;
    assert(asig_lookup_init(&self, 8000, 16, &table, &signals.source, NULL) == ASIG_OK);

    for (int block = 0; block < 4; block++)
    {
        asig_lookup_process(&self);
        for (int i = 0; i < 16; i++)
        {
            if (i % 3 == 1)
            {
                test_close(self.base.data[i], 4);
            }
            else if (i % 3 == 0)
            {
                assert(self.base.data[i] > 2 && self.base.data[i] < 2.05);
            }
            else
            {
                assert(self.base.data[i] > 5.95 && self.base.data[i] < 6);
            }
        }
    }

    asig_lookup_destroy(&self);

    return 0;
}
