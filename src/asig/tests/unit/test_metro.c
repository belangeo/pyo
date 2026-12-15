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

/* After its initial transition, a metronome keeps the configured sample interval. */
int main(void)
{
    asig_metro self;
    assert(asig_metro_init(&self, 8000, 16, 0, NULL) == ASIG_OK);
    assert(asig_metro_set_time(&self, 4.0 / 8000) == ASIG_OK);
    asig_metro_play(&self);
    int previous = -1, events = 0;
    for (int block = 0; block < 3; block++)
    {
        asig_metro_process(&self);
        for (int i = 0; i < 16; i++)
        {
            assert(self.base.data[i] == 0 || self.base.data[i] == 1);
            if (self.base.data[i] == 1)
            {
                int position = block * 16 + i;
                if (events > 1)
                {
                    assert(position - previous == 4);
                }

                previous = position;
                events++;
            }
        }
    }

    assert(events >= 10);
    asig_metro_destroy(&self);

    return 0;
}
