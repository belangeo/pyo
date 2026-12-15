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

#include <math.h>
#include <stdio.h>

int main(void)
{
    asig_server server;
    asig_data_table table = {0};
    asig_table_write writer = {0};
    asig_table_read reader = {0};
    asig_sample input[64], positions[64];
    asig_stream signal, position;
    float output[64];
    int result = 1;

    asig_server_init(&server, NULL);
    if (asig_server_configure(&server, 48000, 64, 1) != ASIG_OK ||
        asig_data_table_init_from_server(&table, 1024, &server, NULL) != ASIG_OK)
    {
        goto cleanup;
    }

    asig_stream_init(&signal, 64, input, NULL, NULL);
    asig_stream_init(&position, 64, positions, NULL, NULL);
    if (asig_table_write_init_from_server(&writer, &server, &table.table, &signal, &position, NULL) != ASIG_OK ||
        asig_table_read_init_from_server(&reader, &server, &table.table, NULL) != ASIG_OK)
    {
        goto cleanup;
    }

    writer.mode = 1;
    if (asig_server_add(&server, &writer.base.stream) != ASIG_OK ||
        asig_server_add(&server, &reader.base.stream) != ASIG_OK)
    {
        goto cleanup;
    }

    asig_table_write_play(&writer);
    for (int block = 0; block < 16; block++)
    {
        for (int i = 0; i < 64; i++)
        {
            int index = block * 64 + i;
            input[i] = sin(index * 6.283185307179586 / 1024);
            positions[i] = index;
        }

        asig_server_process(&server, output, NULL, NULL);
    }

    asig_table_write_stop(&writer);
    asig_table_read_set_freq(&reader, 48000.0 / 1024);
    asig_table_read_set_loop(&reader, 1);
    asig_table_read_play(&reader);
    reader.base.stream.todac = 1;
    double energy = 0;
    for (int block = 0; block < 16; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 64; i++)
        {
            energy += output[i] * output[i];
        }
    }

    printf("Recorded and replayed 1024 samples; energy %.6f\n", energy);
    result = fabs(energy - 512) < .01 ? 0 : 1;

cleanup:
    asig_table_read_destroy(&reader);
    asig_table_write_destroy(&writer);
    asig_data_table_destroy(&table);
    asig_server_destroy(&server);
    return result;
}
