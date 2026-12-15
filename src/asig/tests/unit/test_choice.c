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

/* Choice outputs are members of the configured discrete set, including after replacement. */
int main(void)
{
    const asig_sample choices[3] = {-2, 3, 7};
    uint32_t seed = 12345;
    asig_choice self;
    assert(asig_choice_init(&self, 8000, 16, choices, 3, &seed, NULL) == ASIG_OK);
    assert(asig_choice_set_freq(&self, 8000, NULL) == ASIG_OK);
    int seen = 0;
    for (int block = 0; block < 16; block++)
    {
        asig_choice_process(&self);
        for (int i = 0; i < 16; i++)
        {
            double value = self.base.data[i];
            assert(value == -2 || value == 3 || value == 7);
            seen |= value == -2 ? 1 : value == 3 ? 2 : 4;
        }
    }

    assert(seen == 7);
    const asig_sample replacement[1] = {19};
    assert(asig_choice_set_choice(&self, replacement, 1) == ASIG_OK);
    asig_choice_process(&self);
    test_constant(self.base.data, 16, 19);
    asig_choice_destroy(&self);

    return 0;
}
