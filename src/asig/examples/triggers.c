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
    asig_server server = {0};
    asig_metro metro = {0};
    asig_trig_env envelope = {0}, chained = {0};
    asig_sine oscillator = {0};
    asig_sample shape[] = {0, 1, (asig_sample).5, 0, 0};
    asig_table table;
    int result = 1;
    asig_table_init(&table, shape, 4, 48000);
    if (asig_server_init(&server, NULL) != ASIG_OK ||
        asig_server_configure(&server, 48000, 64, 1) != ASIG_OK ||
        asig_metro_init_from_server(&metro, &server, 0, NULL) != ASIG_OK ||
        asig_trig_env_init_from_server(&envelope, &server, &metro.base.stream, &table, NULL) != ASIG_OK ||
        asig_trig_env_init_from_server(
            &chained,
            &server,
            asig_trig_env_get_completion(&envelope),
            &table,
            NULL
        ) != ASIG_OK ||
        asig_sine_init_from_server(&oscillator, &server, NULL) != ASIG_OK)
    {
        goto cleanup;
    }

    asig_metro_set_time(&metro, .01);
    asig_trig_env_set_dur(&envelope, .0031);
    asig_trig_env_set_dur(&chained, .0017);
    asig_object_set_mul_stream(&oscillator.base, &envelope.base.stream);
    asig_stream *streams[] = {
        &metro.base.stream, &envelope.base.stream, &chained.base.stream, &oscillator.base.stream
    };
    for (size_t i = 0; i < sizeof(streams) / sizeof(*streams); i++)
    {
        if (asig_server_add(&server, streams[i]) != ASIG_OK)
        {
            goto cleanup;
        }

        asig_stream_start(streams[i], 0, 0, 0, i == 3);
    }

    /* Retain full output buffers and absolute event indices for the complete chain and idle tail. */
    float audio[2048];
    int starts[32], ends[32], chained_ends[32];
    int start_count = 0, end_count = 0, chained_count = 0;
    double energy = 0;
    for (int block = 0; block < 32; block++)
    {
        if (block == 24)
        {
            asig_metro_stop(&metro);
        }

        asig_server_process(&server, audio + block * 64, NULL, NULL);
        for (int i = 0; i < 64; i++)
        {
            int sample = block * 64 + i;
            if (!isfinite(audio[sample]))
            {
                goto cleanup;
            }

            energy += audio[sample] * audio[sample];
            if (metro.base.data[i] == 1)
            {
                starts[start_count++] = sample;
            }

            if (envelope.triggers[i] == 1)
            {
                ends[end_count++] = sample;
            }

            if (chained.triggers[i] == 1)
            {
                chained_ends[chained_count++] = sample;
            }
        }
    }

    if (start_count != 4 || end_count != start_count || chained_count != end_count || energy <= 0)
    {
        goto cleanup;
    }

    for (int i = 0; i < start_count; i++)
    {
        if (!(starts[i] < ends[i] && ends[i] < chained_ends[i]))
        {
            goto cleanup;
        }

        printf("event %d: start %d, envelope end %d, chained end %d\n", i, starts[i], ends[i], chained_ends[i]);
    }

    for (int i = 1920; i < 2048; i++)
    {
        if (audio[i] != 0)
        {
            goto cleanup;
        }
    }

    result = 0;
cleanup:
    asig_sine_destroy(&oscillator);
    asig_trig_env_destroy(&chained);
    asig_trig_env_destroy(&envelope);
    asig_metro_destroy(&metro);
    asig_server_destroy(&server);
    return result;
}
