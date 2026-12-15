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

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>

#include "asig.h"

#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Allocator fault injection, outstanding storage and callback allocation accounting. */
typedef struct
{
    int remaining;
    int live;
    int calls;
} allocation_state;

static void *allocate(void *context, size_t bytes)
{
    allocation_state *state = context;
    state->calls++;
    if (state->remaining-- == 0)
    {
        return NULL;
    }

    void *memory = malloc(bytes);
    if (memory)
    {
        state->live++;
    }

    return memory;
}

static void release(void *context, void *memory)
{
    allocation_state *state = context;
    if (memory)
    {
        state->live--;
        free(memory);
    }
}

static void *resize(void *context, void *memory, size_t bytes)
{
    (void)context;

    return realloc(memory, bytes);
}

/* Complete original half-circle measurement count. */
static const int measured_directions = 368;

static asig_sample *measurements(int length)
{
    size_t count = 0;
    for (int row = 0; row < 14; row++)
    {
        count += (size_t)asig_hrtf_data_row_count(row);
    }

    assert(count == (size_t)measured_directions);
    asig_sample *samples = malloc(count * (size_t)length * 2 * sizeof(asig_sample));
    assert(samples);
    for (size_t ear = 0; ear < 2; ear++)
    {
        for (size_t direction = 0; direction < count; direction++)
        {
            for (int sample = 0; sample < length; sample++)
            {
                samples[(ear * count + direction) * length + sample] =
                    sin((sample + 1) * .13 + direction * .03 + ear * .2) * exp(-sample * .15) * .1;
            }
        }
    }

    return samples;
}

static void test_failures_and_configuration(void)
{
    int length = 32;
    asig_sample *samples = measurements(length);
    asig_hrtf_data data;
    size_t ear_samples = (size_t)measured_directions * length;
    for (int fail = 0; fail < 5; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_hrtf_data_init(&data, length, samples, samples + ear_samples, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_hrtf_data_destroy(&data);
        assert(state.live == 0);
    }

    assert(asig_hrtf_data_init(&data, length, samples, samples + ear_samples, NULL) == ASIG_OK);
    free(samples);
    asig_sample input[36] = {0};
    asig_stream source, short_stream;
    asig_stream_init(&source, 36, input, NULL, NULL);
    asig_stream_init(&short_stream, 1, input, NULL, NULL);
    for (int fail = 0; fail < 6; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_hrtf hrtf;
        asig_status status = asig_hrtf_init(&hrtf, 8000, 17, &source, &data, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        if (status == ASIG_OK)
        {
            assert(asig_hrtf_set_input(&hrtf, &short_stream) == ASIG_INVALID_ARGUMENT);
            assert(asig_hrtf_set_azi(&hrtf, 10, &short_stream) == ASIG_INVALID_ARGUMENT);
            assert(hrtf.input == &source && hrtf.azi == 0 && !hrtf.azi_stream);
            assert(asig_hrtf_set_azi(&hrtf, NAN, NULL) == ASIG_OK);
            assert(asig_hrtf_set_ele(&hrtf, NAN, NULL) == ASIG_OK);
            asig_hrtf_process(&hrtf);
            assert(isfinite(hrtf.hrtf_last_azi) && isfinite(hrtf.hrtf_last_ele));
        }

        asig_hrtf_destroy(&hrtf);
        asig_hrtf_destroy(&hrtf);
        assert(state.live == 0);
        state.remaining = fail;
        asig_binaural binaural;
        status = asig_binaural_init(&binaural, 8000, 17, &source, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        if (status == ASIG_OK)
        {
            assert(asig_binaural_set_input(&binaural, &short_stream) == ASIG_INVALID_ARGUMENT);
            assert(asig_binaural_set_azi(&binaural, 10, &short_stream) == ASIG_INVALID_ARGUMENT);
            assert(binaural.input == &source && binaural.azi == 0 && !binaural.azi_stream);
            assert(asig_binaural_set_azi(&binaural, INFINITY, NULL) == ASIG_OK);
            assert(asig_binaural_set_ele(&binaural, NAN, NULL) == ASIG_OK);
            asig_binaural_process(&binaural);
        }

        asig_binaural_destroy(&binaural);
        asig_binaural_destroy(&binaural);
        assert(state.live == 0);
    }

    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 8000, 18, 2) == ASIG_OK);
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        asig_hrtf hrtf;
        asig_binaural binaural;
        assert(asig_hrtf_init_from_server(&hrtf, &server, &source, &data, NULL) == ASIG_OK);
        assert(asig_binaural_init_from_server(&binaural, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(hrtf.base.sr == (factor == 2 ? 16000 : 4000));
        assert(hrtf.base.bufsize == (factor == 2 ? 36 : 9));
        assert(binaural.base.sr == hrtf.base.sr && binaural.base.bufsize == hrtf.base.bufsize);
        asig_hrtf_destroy(&hrtf);
        asig_binaural_destroy(&binaural);
    }

    for (int i = 0; i < 36; i++)
    {
        input[i] = .2;
    }

    asig_hrtf hrtf;
    asig_binaural binaural;
    assert(asig_hrtf_init_from_server(&hrtf, &server, &source, &data, NULL) == ASIG_OK);
    assert(asig_binaural_init_from_server(&binaural, &server, &source, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &hrtf.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &binaural.base.stream) == ASIG_OK);
    asig_output views[4];
    for (int i = 0; i < 4; i++)
    {
        asig_multi_output *base = i < 2 ? &hrtf.base : &binaural.base;
        assert(asig_output_init(
            &views[i],
            8000,
            18,
            asig_multi_output_get_output(base, (size_t)(i % 2)),
            NULL
        ) == ASIG_OK);
        assert(asig_server_add(&server, &views[i].base.stream) == ASIG_OK);
        asig_object_out(&views[i].base, i % 2);
    }

    asig_stream_start(&hrtf.base.stream, 1, 3, 0, 0);
    asig_stream_start(&binaural.base.stream, 1, 3, 0, 0);
    float output[36];
    asig_server_process(&server, output, NULL, NULL);
    assert(hrtf.hrtf_count == 0 && binaural.hrtf_count[0] == 0);
    for (int i = 0; i < 3; i++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!hrtf.base.stream.active && !binaural.base.stream.active);
    assert(hrtf.hrtf_count == 54 % length && binaural.hrtf_count[0] == 54);
    asig_sample previous[72];
    memcpy(previous, hrtf.base.samples, 36 * sizeof(asig_sample));
    memcpy(previous + 36, binaural.base.samples, 36 * sizeof(asig_sample));
    asig_server_process(&server, output, NULL, NULL);
    assert(memcmp(previous, hrtf.base.samples, 36 * sizeof(asig_sample)) == 0);
    assert(memcmp(previous + 36, binaural.base.samples, 36 * sizeof(asig_sample)) == 0);
    for (int i = 0; i < 4; i++)
    {
        assert(views[i].base.stream.active);
    }

    asig_stream_start(&hrtf.base.stream, 0, 0, 0, 0);
    asig_stream_start(&binaural.base.stream, 0, 0, 0, 0);
    asig_object_stop(&views[0].base);
    asig_server_process(&server, output, NULL, NULL);
    assert(hrtf.hrtf_count == 72 % length && binaural.hrtf_count[0] == 72);
    assert(!views[0].base.stream.active && views[1].base.stream.active);
    for (int i = 0; i < 4; i++)
    {
        asig_output_destroy(&views[i]);
    }

    asig_hrtf_destroy(&hrtf);
    asig_binaural_destroy(&binaural);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
    asig_hrtf_data_destroy(&data);
    asig_hrtf_data_destroy(&data);
    assert(!asig_hrtf_data_length_is_valid(0));
    assert(!asig_hrtf_data_length_is_valid(7));
    assert(!asig_hrtf_data_length_is_valid(127));
    assert(asig_hrtf_data_row_count(-1) == 0 && asig_hrtf_data_row_count(14) == 0);
}

int main(int argc, char **argv)
{
    /* Run one existing contract independently when selected by its processor unit. */
    if (argc == 2)
    {
        if (strcmp(argv[1], "hrtf_data") == 0)
        {
            test_failures_and_configuration();

            return 0;
        }

        return 1;
    }

    test_failures_and_configuration();

    return 0;
}
