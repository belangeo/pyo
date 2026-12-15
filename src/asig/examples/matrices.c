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

#include "asig.h"

#include <stdio.h>

int main(void)
{
    asig_server server = {0};
    asig_new_matrix matrix = {0};
    asig_matrix_rec recorder = {0};
    asig_matrix_pointer reader = {0};
    asig_sample input[4] = {0, (asig_sample).5, (asig_sample).75, 1};
    asig_sample x[4] = {(asig_sample).5, (asig_sample).5, (asig_sample).5, (asig_sample).5};
    asig_sample y[4] = {0, 0, 0, 0};
    asig_stream source, x_stream, y_stream;
    asig_stream_init(&source, 4, input, NULL, NULL);
    asig_stream_init(&x_stream, 4, x, NULL, NULL);
    asig_stream_init(&y_stream, 4, y, NULL, NULL);
    int result = 1;
    if (asig_server_init(&server, NULL) != ASIG_OK ||
        asig_server_configure(&server, 48000, 4, 1) != ASIG_OK ||
        asig_new_matrix_init(&matrix, 2, 2, NULL) != ASIG_OK ||
        asig_matrix_rec_init_from_server(&recorder, &server, &matrix.matrix, &source, 0, 0, NULL) != ASIG_OK ||
        asig_matrix_pointer_init_from_server(&reader, &server, &matrix.matrix, &x_stream, &y_stream, NULL) != ASIG_OK)
    {
        goto cleanup;
    }

    /* Registry order exposes the recorder's writes to the reader in the same block. */
    if (asig_server_add(&server, &recorder.base.stream) != ASIG_OK ||
        asig_server_add(&server, &reader.base.stream) != ASIG_OK)
    {
        goto cleanup;
    }

    asig_matrix_rec_play(&recorder);
    asig_object_play(&reader.base);
    float output[4];
    asig_server_process(&server, output, NULL, NULL);
    if (reader.base.data[0] != (asig_sample).5)
    {
        goto cleanup;
    }

    printf("Recorded a 2 x 2 matrix; same-block interpolated sample: %.2f\n", (double)reader.base.data[0]);
    result = 0;

cleanup:
    asig_matrix_pointer_destroy(&reader);
    asig_matrix_rec_destroy(&recorder);
    asig_new_matrix_destroy(&matrix);
    asig_server_destroy(&server);
    return result;
}
