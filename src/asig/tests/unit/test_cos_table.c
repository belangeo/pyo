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

/* Generated samples satisfy analytic landmarks, amplitude bounds and interpolation guard continuity. */
int main(void)
{
    asig_cos_table self;
    assert(asig_cos_table_init(&self, 32, 8000, NULL) == ASIG_OK);
    const asig_table_point points[] = {{0, .25}, {16, .75}, {32, .25}};
    assert(asig_cos_table_generate(&self, points, 3) == ASIG_OK);
    const asig_sample *data = self.storage.table.data;
    test_close(data[0], .25);
    test_close(data[16], .75);
    for (int i = 0; i < 32; i++)
    {
        assert(isfinite(data[i]) && data[i] >= .24 && data[i] <= .76);
    }
    test_close(data[8], .5);
    test_close(data[24], .5);
    test_close(data[32], data[0]);
    asig_cos_table_destroy(&self);

    return 0;
}
