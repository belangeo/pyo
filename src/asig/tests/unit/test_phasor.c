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

/* Phase advances by frequency over sample rate and wraps at one cycle. */
int main(void)
{
    asig_phasor self;
    assert(asig_phasor_init(&self, 8000, 16, NULL) == ASIG_OK);
    assert(asig_phasor_set_freq(&self, 1000, NULL) == ASIG_OK);
    for (int block = 0; block < 4; block++)
    {
        asig_phasor_process(&self);
        for (int i = 0; i < 16; i++)
        {
            test_close(self.base.data[i], (i % 8) / 8.0);
        }
    }

    asig_phasor_destroy(&self);

    return 0;
}
