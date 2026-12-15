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

/* A fixed input and controls render the same samples across block boundaries, with nonzero output. */
int main(void)
{
    test_signals signals, single;
    test_signals_init(&signals, 17);
    test_signals_init(&single, 1);
    asig_new_matrix matrix;
    assert(asig_new_matrix_init(&matrix, 8, 8, NULL) == ASIG_OK);
    for (int row = 0; row <= 8; row++)
    {
        for (int column = 0; column <= 8; column++)
        {
            matrix.matrix.data[row][column] = .25;
        }
    }
    asig_ifft_matrix self, samplewise;
    assert(asig_ifft_matrix_init(
        &self,
        8000,
        17,
        &matrix.matrix,
        &signals.parameter,
        &signals.parameter,
        64,
        0,
        0,
        NULL
    ) == ASIG_OK);
    assert(asig_ifft_matrix_init(
        &samplewise,
        8000,
        1,
        &matrix.matrix,
        &single.parameter,
        &single.parameter,
        64,
        0,
        0,
        NULL
    ) == ASIG_OK);
    double energy = 0;
    for (int block = 0; block < 128; block++)
    {
        for (int i = 0; i < 17; i++)
        {
            int time = block * 17 + i;
            signals.input[i] = .1 * sin(time * .137) + .05 * cos(time * .037);
            signals.control[i] = .25;
        }

        asig_ifft_matrix_process(&self);
        for (int i = 0; i < 17; i++)
        {
            single.input[0] = signals.input[i];
            single.control[0] = signals.control[i];
            asig_ifft_matrix_process(&samplewise);
            for (int channel = 0; channel < 1; channel++)
            {
                double actual = self.base.data[i];
                test_close(actual, samplewise.base.data[0]);
                energy += actual * actual;
            }
        }
    }

    assert(energy > 1e-8);
    asig_ifft_matrix_destroy(&self);
    asig_ifft_matrix_destroy(&samplewise);
    asig_new_matrix_destroy(&matrix);

    return 0;
}
