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

#include "multi_band.h"
#include "output.h"

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Track all allocations and inject a failure at every initialization step. */
typedef struct
{
    int remaining, live, calls;
} multi_band_allocations;

static void *multi_band_allocate(void *context, size_t bytes)
{
    multi_band_allocations *state = context;
    state->calls++;
    if (state->remaining-- == 0)
    {
        return NULL;
    }

    void *data = malloc(bytes);
    state->live += data != NULL;

    return data;
}

static void *multi_band_resize(void *context, void *data, size_t bytes)
{
    if (!data)
    {
        return multi_band_allocate(context, bytes);
    }

    return realloc(data, bytes);
}

static void multi_band_free(void *context, void *data)
{
    multi_band_allocations *state = context;
    if (data)
    {
        state->live--;
        free(data);
    }
}

static void limits_and_failures(void)
{
    asig_sample input[8] = {0};
    asig_stream stream;
    asig_stream_init(&stream, 8, input, NULL, NULL);
    asig_multi_band producer;
    for (int fail = 0; fail < 3; fail++)
    {
        multi_band_allocations allocations = {fail, 0, 0};
        asig_allocator allocator = {&allocations, multi_band_allocate, multi_band_resize, multi_band_free};
        assert(asig_multi_band_init(&producer, 48000, 8, &stream, 16, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_multi_band_destroy(&producer);
        assert(allocations.live == 0);
    }

    assert(asig_multi_band_init(&producer, NAN, 8, &stream, 4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_multi_band_init(&producer, 48000, 9, &stream, 4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_multi_band_init(&producer, 48000, 8, NULL, 4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_multi_band_init(&producer, 48000, 8, &stream, INT_MIN, NULL) == ASIG_OK);
    assert(producer.nbands == 2 && producer.base.output_count == 2);
    asig_multi_band_destroy(&producer);
    assert(asig_multi_band_init(&producer, 48000, 8, &stream, INT_MAX, NULL) == ASIG_OK);
    assert(producer.nbands == 16 && producer.base.output_count == 16);
    assert(asig_multi_band_get_output(&producer, 16) == NULL);
    assert(asig_multi_band_get_output(NULL, 0) == NULL);
    double values[15];
    for (int i = 0; i < 15; i++)
    {
        values[i] = 12000 - i * 500.125;
    }

    asig_multi_band saved = producer;
    assert(asig_multi_band_set_frequencies(&producer, values, 14) == ASIG_INVALID_ARGUMENT);
    assert(asig_multi_band_set_frequencies(&producer, NULL, 15) == ASIG_INVALID_ARGUMENT);
    for (int invalid = 0; invalid < 3; invalid++)
    {
        values[13] = invalid == 0 ? NAN : invalid == 1 ? INFINITY : 0;
        assert(asig_multi_band_set_frequencies(&producer, values, 15) == ASIG_INVALID_ARGUMENT);
        assert(memcmp(&producer, &saved, sizeof(producer)) == 0);
    }

    values[13] = 1700.123456789;
    values[14] = -130.123456789;
    assert(asig_multi_band_set_frequencies(&producer, values, 15) == ASIG_OK);
    assert(memcmp(producer.frequencies, values, sizeof(values)) == 0);
    assert(asig_multi_band_set_input(&producer, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_multi_band_set_input(&producer, &producer.base.outputs[4]) == ASIG_INVALID_ARGUMENT);
    asig_stream short_input;
    asig_stream_init(&short_input, 7, input, NULL, NULL);
    assert(asig_multi_band_set_input(&producer, &short_input) == ASIG_INVALID_ARGUMENT);
    assert(producer.input == &stream);
    assert(asig_multi_band_set_input(&producer, &stream) == ASIG_OK);
    asig_multi_band_destroy(&producer);
}

static void scheduling_and_resampling(void)
{
    for (int factor = -2; factor <= 2; factor += 4)
    {
        asig_server server;
        assert(asig_server_init(&server, NULL) == ASIG_OK);
        assert(asig_server_configure(&server, 48000, 16, 1) == ASIG_OK);
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        int frames = asig_server_get_buffer_size(&server);
        asig_sample input[32];
        for (int i = 0; i < frames; i++)
        {
            input[i] = i == 0 ? 1 : 0;
        }

        asig_stream stream;
        asig_stream_init(&stream, frames, input, NULL, NULL);
        asig_multi_band producer;
        assert(asig_multi_band_init_from_server(&producer, &server, &stream, 4, NULL) == ASIG_OK);
        assert(producer.base.bufsize == frames);
        assert(producer.base.sr == asig_server_get_sample_rate(&server));
        asig_server_end_resampling(&server);
        assert(producer.base.bufsize == frames);
        assert(asig_server_add(&server, &producer.base.stream) == ASIG_OK);
        asig_stream_start(&producer.base.stream, 0, 0, 0, 1);
        float output[16];
        asig_server_process(&server, output, NULL, NULL);
        assert(producer.base.stream.active);
        asig_stream_stop(&producer.base.stream);
        assert(!producer.base.stream.active);
        asig_multi_band_destroy(&producer);
        assert(server.stream_count == 0);
        asig_server_destroy(&server);
    }
}

int main(void)
{
    limits_and_failures();
    scheduling_and_resampling();
    puts("MultiBand native tests passed.");

    return 0;
}
