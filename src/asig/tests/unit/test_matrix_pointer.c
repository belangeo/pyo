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

/* Bilinear interpolation at a cell center is the mean of its four corners. */
int main(void)
{
    asig_new_matrix matrix;
    assert(asig_new_matrix_init(&matrix, 2, 2, NULL) == ASIG_OK);
    asig_matrix_put(&matrix.matrix, 0, 0, 0);
    asig_matrix_put(&matrix.matrix, 1, 0, 1);
    asig_matrix_put(&matrix.matrix, 0, 1, 2);
    asig_matrix_put(&matrix.matrix, 1, 1, 3);
    test_signals signals;
    test_signals_init(&signals, 16);
    for (int i = 0; i < 16; i++)
    {
        signals.input[i] = signals.control[i] = .25;
    }

    asig_matrix_pointer self;
    assert(asig_matrix_pointer_init(
        &self,
        8000,
        16,
        &matrix.matrix,
        &signals.source,
        &signals.parameter,
        NULL
    ) == ASIG_OK);
    asig_matrix_pointer_process(&self);
    test_constant(self.base.data, 16, 1.5);
    asig_matrix_pointer_destroy(&self);
    asig_new_matrix_destroy(&matrix);

    return 0;
}
