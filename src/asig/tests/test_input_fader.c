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

static void near(asig_sample actual, asig_sample expected)
{
    if (isnan(expected))
    {
        assert(isnan(actual));

        return;
    }

    if (isinf(expected))
    {
        assert(actual == expected);

        return;
    }

#ifdef ASIG_USE_DOUBLE
    assert(fabs(actual - expected) <= 1e-12 * (1 + fabs(expected)));
#else
    assert(fabs(actual - expected) <= 2e-6 * (1 + fabs(expected)));
#endif // ASIG_USE_DOUBLE
}

static void test_errors_and_completion(void)
{
    asig_sample first[64], second[64];
    for (int i = 0; i < 64; i++)
    {
        first[i] = .25;
        second[i] = .75;
    }

    asig_stream inputs[2], short_input;
    asig_stream_init(&inputs[0], 64, first, NULL, NULL);
    asig_stream_init(&inputs[1], 64, second, NULL, NULL);
    asig_stream_init(&short_input, 1, second, NULL, NULL);
    allocation_state state = {0};
    asig_allocator allocator = {&state, allocate, resize, release};
    asig_input_fader self;
    assert(asig_input_fader_init(&self, 8000, 64, &inputs[0], &allocator) == ASIG_OUT_OF_MEMORY);
    asig_input_fader_destroy(&self);
    assert(state.live == 0);
    assert(asig_input_fader_init(&self, 0, 64, &inputs[0], NULL) == ASIG_INVALID_ARGUMENT);
    asig_input_fader_destroy(&self);
    assert(asig_input_fader_init(&self, 8000, 0, &inputs[0], NULL) == ASIG_INVALID_ARGUMENT);
    asig_input_fader_destroy(&self);
    assert(asig_input_fader_init(&self, 8000, 64, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    asig_input_fader_destroy(&self);
    state.remaining = 100;
    assert(asig_input_fader_init(&self, 8000, 64, &inputs[0], &allocator) == ASIG_OK);
    assert(self.inputs[1] == NULL && self.switcher == 0);
    assert(asig_input_fader_set_input(&self, &inputs[1], 0) == ASIG_OK);
    assert(self.fade_time == (asig_sample).0001);
    const asig_input_fader snapshot = self;
    assert(asig_input_fader_set_input(&self, &short_input, .3) == ASIG_INVALID_ARGUMENT);
    assert(asig_input_fader_set_input(&self, NULL, .3) == ASIG_INVALID_ARGUMENT);
    assert(asig_input_fader_set_source(&self, 2, &inputs[0]) == ASIG_INVALID_ARGUMENT);
    assert(asig_input_fader_set_source(&self, -1, &inputs[0]) == ASIG_INVALID_ARGUMENT);
    assert(asig_input_fader_set_source(&self, 0, &short_input) == ASIG_INVALID_ARGUMENT);
    assert(memcmp(&self, &snapshot, sizeof(self)) == 0);
    int calls = state.calls;
    asig_input_fader_process(&self);
    near(self.base.data[0], .25);
    near(self.base.data[63], .75);
    double elapsed = self.current_time;
    for (int block = 0; block < 3; block++)
    {
        asig_input_fader_process(&self);
        assert(self.current_time == elapsed);
        for (int i = 0; i < 64; i++)
        {
            near(self.base.data[i], .75);
        }
    }

    /* Negative durations complete immediately in the opposite direction. */
    assert(asig_input_fader_set_input(&self, &inputs[0], -1) == ASIG_OK);
    asig_input_fader_process(&self);
    near(self.base.data[0], .25);
    assert(self.switcher == 0);
    assert(state.calls == calls);
    asig_input_fader_destroy(&self);
    assert(state.live == 0);
    assert(asig_input_fader_set_input(&self, &inputs[0], .1) == ASIG_INVALID_ARGUMENT);
    asig_input_fader_destroy(NULL);
}

static void test_configuration_scheduling_and_isolation(void)
{
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 8000, 18, 2) == ASIG_OK);
    server.amp = server.last_amp = server.current_amp = 1;
    asig_sample first[64], second[64];
    for (int i = 0; i < 64; i++)
    {
        first[i] = .25;
        second[i] = .75;
    }

    asig_stream inputs[2];
    asig_stream_init(&inputs[0], 64, first, NULL, NULL);
    asig_stream_init(&inputs[1], 64, second, NULL, NULL);
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        asig_input_fader self;
        assert(asig_input_fader_init_from_server(&self, &server, &inputs[0], NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 16000 : 4000));
        assert(self.base.bufsize == (factor == 2 ? 36 : 9));
        assert(self.sample_to_sec == 1. / self.base.sr);
        asig_input_fader_destroy(&self);
    }

    asig_input_fader self, other;
    assert(asig_input_fader_init_from_server(&self, &server, &inputs[0], NULL) == ASIG_OK);
    assert(asig_input_fader_init_from_server(&other, &server, &inputs[1], NULL) == ASIG_OK);
    assert(self.base.data != other.base.data);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &other.base.stream) == ASIG_OK);
    assert(asig_input_fader_set_input(&self, &inputs[1], .05) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    asig_object_play(&other.base);
    float output[36];
    asig_server_process(&server, output, NULL, NULL);
    assert(self.current_time == 0);
    asig_server_process(&server, output, NULL, NULL);
    assert(output[0] == 0 && output[1] == .25);
    assert(self.current_time > 0 && other.current_time == 0);
    asig_server_process(&server, output, NULL, NULL);
    assert(!self.base.stream.active && other.base.stream.active);
    double elapsed = self.current_time;
    asig_object_play(&self.base);
    assert(self.current_time == elapsed);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.current_time > elapsed);
    asig_input_fader_destroy(&self);
    asig_input_fader_destroy(&other);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

int main(void)
{
    const double rates[] = {8000, 44100, 96000};
    const int frames[] = {1, 7, 17, 64};
    const asig_sample durations[] = {0, -.01, .000001, .0013, .05, 1000000, INFINITY, -INFINITY, NAN};
    test_errors_and_completion();
    test_configuration_scheduling_and_isolation();

    return 0;
}
