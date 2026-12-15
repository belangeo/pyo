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

/* The midpoint between two constant tables is their arithmetic mean. */
int main(void)
{
    asig_sample first_data[9], second_data[9], destination[9] = {0};
    for (int i = 0; i <= 8; i++)
    {
        first_data[i] = .25;
        second_data[i] = .75;
    }

    asig_table first, second, output;
    asig_table_init(&first, first_data, 8, 8000);
    asig_table_init(&second, second_data, 8, 8000);
    asig_table_init(&output, destination, 8, 8000);
    const asig_table *sources[] = {&first, &second};
    test_signals signals;
    test_signals_init(&signals, 16);
    signals.input[0] = .5;
    asig_table_morph self;
    assert(asig_table_morph_init(&self, 8000, 16, &output, &signals.source, sources, 2, NULL) == ASIG_OK);
    asig_table_morph_process(&self);
    test_constant(destination, 8, .5);
    asig_table_morph_destroy(&self);

    return 0;
}
