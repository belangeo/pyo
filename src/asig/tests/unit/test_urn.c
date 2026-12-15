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

/* Every value appears exactly once before the first urn is exhausted. */
int main(void)
{
    uint32_t seed = 12345;
    asig_urn self;
    assert(asig_urn_init(&self, 8000, 1, 7, &seed, NULL) == ASIG_OK);
    assert(asig_urn_set_freq(&self, 8000, NULL) == ASIG_OK);
    unsigned seen = 0;
    for (int i = 0; i < 7; i++)
    {
        asig_urn_process(&self);
        int value = (int)self.base.data[0];
        assert(value >= 0 && value < 7);
        assert(!(seen & (1u << value)));
        seen |= 1u << value;
    }

    assert(seen == 127);
    asig_urn_destroy(&self);

    return 0;
}
