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

#include "band_splitter.h"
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

/* Count all allocation attempts and live storage blocks. */
typedef struct
{
    int calls, live, fail_at;
} allocation_state;

static void *allocate(void *context, size_t bytes)
{
    allocation_state *state = context;
    if (++state->calls == state->fail_at)
    {
        return NULL;
    }

    void *pointer = malloc(bytes);
    if (pointer)
    {
        state->live++;
    }

    return pointer;
}

static void *resize(void *context, void *pointer, size_t bytes)
{
    if (!pointer)
    {
        return allocate(context, bytes);
    }

    allocation_state *state = context;
    if (++state->calls == state->fail_at)
    {
        return NULL;
    }

    return realloc(pointer, bytes);
}

static void release(void *context, void *pointer)
{
    allocation_state *state = context;
    if (pointer)
    {
        assert(state->live > 0);
        state->live--;
        free(pointer);
    }
}

static void compare(const asig_sample *actual, const asig_sample *expected, size_t count)
{
    for (size_t i = 0; i < count; ++i)
    {
        if (isnan(expected[i]))
        {
            assert(isnan(actual[i]));
        }
        else if (memcmp(actual + i, expected + i, sizeof(*actual)))
        {
            fprintf(stderr, "sample %zu: got %.17g, expected %.17g\n", i, actual[i], expected[i]);
            abort();
        }
    }
}

static void test_arguments_and_allocations(void)
{
    asig_sample data[17] = {0};
    asig_stream input, short_input;
    asig_stream_init(&input, 17, data, NULL, NULL);
    asig_stream_init(&short_input, 16, data, NULL, NULL);
    asig_band_splitter self;
    assert(asig_band_splitter_init(NULL, 48000, 17, &input, 6, 20, 20000, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_band_splitter_init(&self, 48000, 17, NULL, 6, 20, 20000, NULL) == ASIG_INVALID_ARGUMENT);
    asig_band_splitter_destroy(&self);
    assert(asig_band_splitter_init(&self, 48000, 17, &short_input, 6, 20, 20000, NULL) == ASIG_INVALID_ARGUMENT);
    asig_band_splitter_destroy(&self);
    assert(asig_band_splitter_init(&self, 48000, 0, &input, 6, 20, 20000, NULL) == ASIG_INVALID_ARGUMENT);
    asig_band_splitter_destroy(&self);
    assert(asig_band_splitter_init(&self, 48000, 17, &input, 0, 20, 20000, NULL) == ASIG_INVALID_ARGUMENT);
    asig_band_splitter_destroy(&self);
    assert(asig_band_splitter_init(&self, 48000, 17, &input, -1, 20, 20000, NULL) == ASIG_INVALID_ARGUMENT);
    asig_band_splitter_destroy(&self);
    assert(!asig_multi_output_size_is_valid(INT_MAX, SIZE_MAX));
    const double bad[] = {0, -1, NAN, INFINITY};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i)
    {
        assert(asig_band_splitter_init(&self, bad[i], 17, &input, 6, 20, 20000, NULL) == ASIG_INVALID_ARGUMENT);
        asig_band_splitter_destroy(&self);
        assert(asig_band_splitter_init(&self, 48000, 17, &input, 6, bad[i], 20000, NULL) == ASIG_INVALID_ARGUMENT);
        asig_band_splitter_destroy(&self);
        assert(asig_band_splitter_init(&self, 48000, 17, &input, 6, 20, bad[i], NULL) == ASIG_INVALID_ARGUMENT);
        asig_band_splitter_destroy(&self);
    }

    allocation_state state = {0};
    asig_allocator allocator = {&state, allocate, resize, release};
    asig_allocator invalid = allocator;
    invalid.alloc = NULL;
    assert(asig_band_splitter_init(&self, 48000, 17, &input, 6, 20, 20000, &invalid) == ASIG_INVALID_ARGUMENT);
    assert(state.calls == 0);
    asig_band_splitter_destroy(&self);
    const int allocation_bands[] = {6, 512};
    for (size_t variant = 0; variant < sizeof(allocation_bands) / sizeof(allocation_bands[0]); ++variant)
    {
        for (int failure = 1; failure <= 3; ++failure)
        {
            state.calls = 0;
            state.fail_at = failure;
            assert(asig_band_splitter_init(
                &self,
                48000,
                17,
                &input,
                allocation_bands[variant],
                20,
                20000,
                &allocator
            ) == ASIG_OUT_OF_MEMORY);
            assert(state.live == 0);
            asig_band_splitter_destroy(&self);
            asig_band_splitter_destroy(&self);
        }
    }

    state.calls = 0;
    state.fail_at = 0;
    assert(asig_band_splitter_init(&self, 48000, 17, &input, 6, 20, 20000, &allocator) == ASIG_OK);
    assert(state.calls == 3 && state.live == 3);
    assert(!self.base.stream.active && !self.base.stream.server && !self.base.stream.data);
    assert(!asig_band_splitter_get_output(NULL, 0));
    assert(!asig_band_splitter_get_output(&self, 6));
    assert(!asig_band_splitter_get_output(&self, SIZE_MAX));
    const asig_stream *first = asig_band_splitter_get_output(&self, 0);
    assert(first && !first->process && first->bufsize == 17);
    assert(asig_band_splitter_set_input(&self, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_band_splitter_set_input(&self, &short_input) == ASIG_INVALID_ARGUMENT);
    assert(asig_band_splitter_set_input(&self, first) == ASIG_INVALID_ARGUMENT);
    assert(self.input == &input);
    assert(asig_band_splitter_set_q_stream(&self, &short_input) == ASIG_INVALID_ARGUMENT);
    assert(asig_band_splitter_set_q_stream(&self, &input) == ASIG_OK);
    assert(asig_band_splitter_set_q(&self, 0) == ASIG_OK);
    assert(self.q == 0 && self.q_stream == NULL);
    assert(asig_band_splitter_set_q(&self, NAN) == ASIG_OK);
    assert(isnan(self.q));
    assert(asig_band_splitter_set_q(&self, INFINITY) == ASIG_OK);
    assert(isinf(self.q));
    assert(asig_band_splitter_set_q(&self, -2) == ASIG_OK);
    assert(self.q == -2 && self.q_stream == NULL);
    int calls = state.calls;
    asig_band_splitter_process(&self);
    assert(state.calls == calls);
    assert(asig_band_splitter_get_output(&self, 0) == first);
    asig_band_splitter_destroy(&self);
    asig_band_splitter_destroy(&self);
    asig_band_splitter_destroy(NULL);
    assert(state.live == 0);
}

static void test_views_and_scheduling(void)
{
    enum
    {
        FRAMES = 17,
        BANDS = 5
    };
    asig_sample input_data[FRAMES * 2];
    for (int i = 0; i < FRAMES * 2; ++i)
    {
        input_data[i] = (asig_sample)(0.1 + i * 0.01);
    }

    asig_stream input;
    asig_stream_init(&input, FRAMES * 2, input_data, NULL, NULL);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, FRAMES, 1) == ASIG_OK);
    assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    asig_band_splitter self;
    assert(asig_band_splitter_init_from_server(&self, &server, &input, BANDS, 20, 20000, NULL) == ASIG_OK);
    assert(self.base.sr == 96000 && self.base.bufsize == FRAMES * 2);
    asig_server_end_resampling(&server);
    assert(self.base.sr == 96000 && self.base.bufsize == FRAMES * 2);
    asig_band_splitter_destroy(&self);
    assert(asig_band_splitter_init_from_server(&self, &server, &input, BANDS, 20, 20000, NULL) == ASIG_OK);
    asig_output first, second;
    const asig_stream *raw = asig_band_splitter_get_output(&self, 2);
    assert(asig_output_init(&first, 48000, FRAMES, raw, NULL) == ASIG_OK);
    assert(asig_output_init(&second, 48000, FRAMES, raw, NULL) == ASIG_OK);
    asig_object_set_mul(&first.base, 2);
    asig_object_set_add(&first.base, 0.25);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &first.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &second.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 0, 0, 0);
    asig_object_play(&first.base);
    asig_object_play(&second.base);
    float output[FRAMES];
    asig_server_process(&server, output, NULL, NULL);
    assert(self.init);
    asig_server_process(&server, output, NULL, NULL);
    assert(!self.init);
    for (int i = 0; i < FRAMES; ++i)
    {
        asig_sample expected = (asig_sample)2 * raw->data[i] + (asig_sample)0.25;
        compare(first.base.data + i, &expected, 1);
        assert(second.base.data[i] == raw->data[i]);
    }

    asig_sample previous[FRAMES];
    memcpy(previous, raw->data, sizeof(previous));
    asig_sample state = self.y1[2];
    asig_output_process(&first);
    asig_output_process(&second);
    compare(raw->data, previous, FRAMES);
    assert(self.y1[2] == state);
    asig_stream_stop(&self.base.stream);
    asig_server_process(&server, output, NULL, NULL);
    compare(raw->data, previous, FRAMES);
    compare(second.base.data, previous, FRAMES);
    asig_output_destroy(&first);
    asig_output_destroy(&second);
    asig_band_splitter_destroy(&self);
    assert(server.stream_count == 0);
    assert(asig_band_splitter_init_from_server(&self, &server, &input, BANDS, 20, 20000, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_server_destroy(&server);
    assert(self.base.stream.server == NULL);
    asig_band_splitter_destroy(&self);
}

int main(void)
{
    test_arguments_and_allocations();

    test_views_and_scheduling();
    puts("BandSplitter reference, Q transitions, allocation, views and scheduling passed");

    return 0;
}
