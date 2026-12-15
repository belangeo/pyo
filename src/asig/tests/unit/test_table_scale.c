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

/* Scaling writes mul/add-transformed samples to the destination and preserves the source. */
int main(void)
{
    asig_sample source[9] = {0, 1, 2, 3, 4, 5, 6, 7, 0};
    asig_sample destination[9] = {0};
    asig_table input, output;
    asig_table_init(&input, source, 8, 8000);
    asig_table_init(&output, destination, 8, 8000);
    asig_table_scale self;
    assert(asig_table_scale_init(&self, 8000, 16, &input, &output, NULL) == ASIG_OK);
    asig_object_set_mul(&self.base, 2);
    asig_object_set_add(&self.base, 1);
    asig_table_scale_process(&self);
    for (int i = 0; i < 8; i++)
    {
        test_close(source[i], i);
        test_close(destination[i], i * 2 + 1);
    }

    asig_table_scale_destroy(&self);

    return 0;
}
