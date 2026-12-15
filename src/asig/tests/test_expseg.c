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

#include "expseg.h"

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Exhaustive failure injection and allocation/free accounting. */
typedef struct
{
    int remaining;
    int live;
    int allocations;
    int releases;
} expseg_allocations;

static void *test_allocate(void *context, size_t bytes)
{
    expseg_allocations *state = context;
    state->allocations++;
    if (state->remaining-- == 0)
    {
        return NULL;
    }

    void *data = malloc(bytes);
    state->live += data != NULL;

    return data;
}

static void *test_resize(void *context, void *data, size_t bytes)
{
    if (!data)
    {
        return test_allocate(context, bytes);
    }

    return realloc(data, bytes);
}

static void test_free(void *context, void *data)
{
    expseg_allocations *state = context;
    if (data)
    {
        state->live--;
        state->releases++;
        free(data);
    }
}

static void validation_and_failures(void)
{
    double times[] = {0, 0.01};
    double targets[] = {0.3, 0.9};
    asig_expseg object;
    for (int failure = 0; failure < 3; failure++)
    {
        expseg_allocations allocations = {failure, 0, 0, 0};
        asig_allocator allocator = {&allocations, test_allocate, test_resize, test_free};
        assert(asig_expseg_init(&object, 48000, 17, times, targets, 2, 0, 0, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_expseg_destroy(&object);
        assert(allocations.live == 0);
    }

    expseg_allocations allocations = {INT_MAX, 0, 0, 0};
    asig_allocator allocator = {&allocations, test_allocate, test_resize, test_free};
    assert(asig_expseg_init(&object, 48000, 17, times, targets, 2, 0, 0, &allocator) == ASIG_OK);
    assert(asig_expseg_set_points(&object, times, targets, 2) == ASIG_OK);
    asig_expseg saved = object;
    for (int failure = 0; failure < 2; failure++)
    {
        allocations.remaining = failure;
        int live = allocations.live;
        assert(asig_expseg_set_points(&object, times, targets, 2) == ASIG_OUT_OF_MEMORY);
        assert(memcmp(&saved, &object, sizeof(object)) == 0);
        assert(allocations.live == live);
    }

    assert(asig_expseg_set_points(&object, NULL, targets, 2) == ASIG_INVALID_ARGUMENT);
    assert(asig_expseg_set_points(&object, times, NULL, 2) == ASIG_INVALID_ARGUMENT);
    assert(asig_expseg_set_points(&object, times, targets, 0) == ASIG_INVALID_ARGUMENT);
    assert(asig_expseg_set_points(&object, times, targets, -1) == ASIG_INVALID_ARGUMENT);
    times[0] = 0.1;
    assert(asig_expseg_set_points(&object, times, targets, 2) == ASIG_INVALID_ARGUMENT);
    times[0] = NAN;
    assert(asig_expseg_set_points(&object, times, targets, 2) == ASIG_INVALID_ARGUMENT);
    assert(memcmp(&saved, &object, sizeof(object)) == 0);
    asig_expseg_destroy(&object);
    assert(allocations.live == 0);
    times[0] = -0.01;
    assert(asig_expseg_init(&object, 48000, 17, times, targets, 2, 0, 0, NULL) == ASIG_OK);
    asig_expseg_play(&object);
    asig_expseg_process(&object);
    asig_expseg_stop(&object);
    assert(!object.ok_to_pause && !object.base.stream.active && object.base.data[0] == 0);
    asig_expseg_destroy(&object);
    times[0] = 0;
    assert(asig_expseg_init(&object, NAN, 17, times, targets, 2, 0, 0, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_expseg_init(&object, 48000, 0, times, targets, 2, 0, 0, NULL) == ASIG_INVALID_ARGUMENT);
}

static void singleton_and_ieee(void)
{
    double times[] = {0, INFINITY};
    double targets[] = {0.2, 1};
    asig_expseg object;
    assert(asig_expseg_init(&object, 48000, 7, times, targets, 1, 1, 0, NULL) == ASIG_OK);
    asig_expseg_play(&object);
    asig_expseg_process(&object);
    for (int i = 0; i < 7; i++)
    {
        assert(object.base.data[i] == (asig_sample)0.2);
    }

    assert(asig_expseg_set_points(&object, times, targets, 2) == ASIG_OK);
    assert(asig_expseg_set_exp(&object, -1) == ASIG_OK);
    asig_expseg_restart(&object);
    asig_expseg_process(&object);
    assert(isinf(object.base.data[0]));
    assert(asig_expseg_set_exp(&object, NAN) == ASIG_OK);
    asig_expseg_restart(&object);
    asig_expseg_process(&object);
    assert(isnan(object.base.data[0]));
    asig_expseg_destroy(&object);
}

static void scheduling_and_snapshots(void)
{
    for (int factor = -2; factor <= 2; factor += 4)
    {
        asig_server server;
        assert(asig_server_init(&server, NULL) == ASIG_OK);
        assert(asig_server_configure(&server, 48000, 16, 1) == ASIG_OK);
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        double times[] = {0, 0.1};
        double targets[] = {0.3, 0.9};
        asig_expseg object;
        assert(asig_expseg_init_from_server(&object, &server, times, targets, 2, 0, 0, NULL) == ASIG_OK);
        int frames = asig_server_get_buffer_size(&server);
        double rate = asig_server_get_sample_rate(&server);
        asig_server_end_resampling(&server);
        assert(object.base.bufsize == frames && object.base.sr == rate);
        assert(asig_server_add(&server, &object.base.stream) == ASIG_OK);
        asig_expseg_restart(&object);
        asig_stream_start(&object.base.stream, 1, 1, 0, 0);
        float output[16];
        asig_server_process(&server, output, NULL, NULL);
        assert(object.current_time == 0);
        asig_server_process(&server, output, NULL, NULL);
        assert(object.current_time > 0);
        assert(!object.base.stream.active && object.base.data[0] == 0 && !object.ok_to_pause);
        asig_expseg_destroy(&object);
        assert(server.stream_count == 0);
        asig_server_destroy(&server);
    }
}

static void output_arithmetic_modes(void)
{
    double times[] = {0};
    double targets[] = {0.5};
    asig_sample multipliers[] = {0.7, 0, -0.3, -0.000001, 0.2, 1, 2};
    asig_sample offsets[] = {0.1, -0.2, 0.3, 0, 0.7, -0.5, 0.05};
    asig_stream multiplier_stream, offset_stream;
    asig_stream_init(&multiplier_stream, 7, multipliers, NULL, NULL);
    asig_stream_init(&offset_stream, 7, offsets, NULL, NULL);
    for (int mul_mode = 0; mul_mode < 3; mul_mode++)
    {
        for (int add_mode = 0; add_mode < 3; add_mode++)
        {
            asig_expseg object;
            assert(asig_expseg_init(&object, 48000, 7, times, targets, 1, 0, 0, NULL) == ASIG_OK);
            if (mul_mode == 0)
            {
                asig_object_set_mul(&object.base, 0.73);
            }
            else if (mul_mode == 1)
            {
                asig_object_set_mul_stream(&object.base, &multiplier_stream);
            }
            else
            {
                asig_object_set_div_stream(&object.base, &multiplier_stream);
            }

            if (add_mode == 0)
            {
                asig_object_set_add(&object.base, 0.17);
            }
            else if (add_mode == 1)
            {
                asig_object_set_add_stream(&object.base, &offset_stream);
            }
            else
            {
                asig_object_set_sub_stream(&object.base, &offset_stream);
            }

            asig_expseg_play(&object);
            asig_expseg_process(&object);
            for (int i = 0; i < 7; i++)
            {
                asig_sample raw = 0.5;
                asig_sample multiplier = mul_mode == 0 ? (asig_sample)0.73 : multipliers[i];
                asig_sample expected;
                if (mul_mode == 2)
                {
                    if (multiplier < 0.00001 && multiplier > -0.00001)
                    {
                        multiplier = 0.00001;
                    }

                    expected = raw / multiplier;
                }
                else
                {
                    expected = multiplier * raw;
                }

                if (add_mode == 0)
                {
                    expected += (asig_sample)0.17;
                }
                else if (add_mode == 1)
                {
                    expected += offsets[i];
                }
                else
                {
                    expected -= offsets[i];
                }

                assert(object.base.data[i] == expected);
            }

            asig_expseg_destroy(&object);
        }
    }
}

int main(void)
{
    validation_and_failures();
    singleton_and_ieee();
    output_arithmetic_modes();
    scheduling_and_snapshots();
    puts("Expseg native tests passed.");

    return 0;
}
