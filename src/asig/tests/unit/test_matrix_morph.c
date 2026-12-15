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

/* A midpoint morph interpolates every cell of two matrices to its arithmetic mean. */
int main(void)
{
    asig_new_matrix first, second, destination;
    assert(asig_new_matrix_init(&first, 2, 2, NULL) == ASIG_OK);
    assert(asig_new_matrix_init(&second, 2, 2, NULL) == ASIG_OK);
    assert(asig_new_matrix_init(&destination, 2, 2, NULL) == ASIG_OK);
    for (int y = 0; y <= 2; y++)
    {
        for (int x = 0; x <= 2; x++)
        {
            first.matrix.data[y][x] = .25;
            second.matrix.data[y][x] = .75;
        }
    }

    test_signals signals;
    test_signals_init(&signals, 16);
    signals.input[0] = .5;
    const asig_matrix *sources[] = {&first.matrix, &second.matrix};
    asig_matrix_morph self;
    assert(asig_matrix_morph_init(
        &self,
        8000,
        16,
        &destination.matrix,
        &signals.source,
        sources,
        2,
        NULL
    ) == ASIG_OK);
    asig_matrix_morph_process(&self);
    for (int row = 0; row < 2; row++)
    {
        test_constant(destination.matrix.data[row], 2, .5);
    }

    asig_matrix_morph_destroy(&self);
    asig_new_matrix_destroy(&first);
    asig_new_matrix_destroy(&second);
    asig_new_matrix_destroy(&destination);

    return 0;
}
