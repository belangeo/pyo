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

#include "allpass_wg.h"

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Allocation accounting and failure injection for each of the five owned allocations. */
typedef struct
{
    int remaining;
    int live;
    int calls;
} allpass_allocations;

static void *test_allocate(void *context, size_t bytes)
{
    allpass_allocations *state = context;
    state->calls++;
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
    allpass_allocations *state = context;
    if (data)
    {
        state->live--;
        free(data);
    }
}

static void invalid_controls_and_allocation_failures(void)
{
    asig_sample input[17] = {0};
    asig_stream stream;
    asig_stream_init(&stream, 17, input, NULL, NULL);
    asig_allpass_wg object;
    for (int failure = 0; failure < 5; failure++)
    {
        allpass_allocations allocations = {failure, 0, 0};
        asig_allocator allocator = {&allocations, test_allocate, test_resize, test_free};
        assert(asig_allpass_wg_init(&object, 48000, 17, &stream, 20, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_allpass_wg_destroy(&object);
        assert(allocations.live == 0);
    }

    double invalid_minimum[] = {0, -1, NAN, INFINITY, 1e-300, 1e100};
    for (size_t i = 0; i < sizeof(invalid_minimum) / sizeof(invalid_minimum[0]); i++)
    {
        assert(asig_allpass_wg_init(&object, 48000, 17, &stream, invalid_minimum[i], NULL) ==
               ASIG_INVALID_ARGUMENT);
        asig_allpass_wg_destroy(&object);
    }

    assert(asig_allpass_wg_init(&object, 10, 17, &stream, 20, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_allpass_wg_init(&object, NAN, 17, &stream, 20, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_allpass_wg_init(&object, 48000, 18, &stream, 20, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_allpass_wg_init(&object, 48000, 17, NULL, 20, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_allpass_wg_init(&object, 48000, 17, &stream, 20, NULL) == ASIG_OK);
    assert(asig_allpass_wg_set_input(&object, &object.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(asig_allpass_wg_set_freq_stream(&object, &object.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(asig_allpass_wg_set_feed_stream(&object, &object.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(asig_allpass_wg_set_detune_stream(&object, &object.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(object.input == &stream);
    assert(asig_allpass_wg_set_freq_stream(&object, &stream) == ASIG_OK);
    assert(asig_allpass_wg_set_freq_stream(&object, NULL) == ASIG_OK);
    assert(object.freq_stream == NULL && object.freq == 100);
    double invalid_detune[] = {NAN, -2, -1.9999};
    for (size_t i = 0; i < sizeof(invalid_detune) / sizeof(invalid_detune[0]); i++)
    {
        assert(asig_allpass_wg_set_detune(&object, invalid_detune[i]) == ASIG_OK);
        asig_allpass_wg_process(&object);
        for (int j = 0; j < 17; j++)
        {
            assert(object.base.data[j] == 0);
        }

        assert(object.in_count == 0 && object.allpass_in_count[0] == 0);
    }

    assert(asig_allpass_wg_set_detune(&object, 0.5) == ASIG_OK);
    assert(asig_allpass_wg_set_freq(&object, NAN) == ASIG_OK);
    asig_allpass_wg_process(&object);
    assert(object.in_count == 0);
    assert(asig_allpass_wg_set_freq(&object, 100) == ASIG_OK);
    asig_allpass_wg_process(&object);
    assert(object.in_count == 17);
    asig_object_set_mul(&object.base, 2);
    asig_object_set_add(&object.base, 0.1);
    asig_allpass_wg_process(&object);
    assert(object.base.data[0] == (asig_sample)0.1);
    asig_allpass_wg_destroy(&object);
}

int main(void)
{

    invalid_controls_and_allocation_failures();
    puts("AllpassWG native tests passed.");

    return 0;
}
