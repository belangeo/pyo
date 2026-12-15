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

#include "asig.h"

#include <assert.h>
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

static void test_failures_and_order(void)
{
    asig_sample samples[4] = {(asig_sample)1e20, 1, (asig_sample)-1e20, 1};
    asig_stream streams[4];
    const asig_stream *inputs[4];
    for (int source = 0; source < 4; source++)
    {
        asig_stream_init(&streams[source], 1, &samples[source], NULL, NULL);
        inputs[source] = &streams[source];
    }

    allocation_state state = {0};
    asig_allocator allocator = {&state, allocate, resize, release};
    for (int failure = 0; failure < 4; failure++)
    {
        state.remaining = failure;
        asig_mix self;
        asig_status status = asig_mix_init(&self, 8000, 1, inputs, 4, &allocator);
        assert(status == (failure < 3 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_mix_destroy(&self);
        asig_mix_destroy(&self);
        assert(state.live == 0);
    }

    asig_mix self;
    state.remaining = 100;
    assert(asig_mix_init(&self, 8000, 1, inputs, 4, &allocator) == ASIG_OK);
    asig_mix_process(&self);
    assert(self.base.data[0] == 1);
    asig_mix snapshot = self;
    state.remaining = 0;
    assert(asig_mix_set_inputs(&self, inputs, 2) == ASIG_OUT_OF_MEMORY);
    assert(memcmp(&self, &snapshot, sizeof(self)) == 0);
    const asig_stream *invalid[] = {NULL};
    assert(asig_mix_set_inputs(&self, invalid, 1) == ASIG_INVALID_ARGUMENT);
    assert(asig_mix_set_inputs(&self, NULL, 1) == ASIG_INVALID_ARGUMENT);
    assert(asig_mix_set_inputs(&self, inputs, SIZE_MAX) == ASIG_INVALID_ARGUMENT);
    assert(memcmp(&self, &snapshot, sizeof(self)) == 0);
    samples[0] = INFINITY;
    samples[2] = 0;
    asig_mix_process(&self);
    assert(isinf(self.base.data[0]) && self.base.data[0] > 0);
    samples[0] = NAN;
    asig_mix_process(&self);
    assert(isnan(self.base.data[0]));
    int calls = state.calls;
    assert(asig_mix_set_inputs(&self, NULL, 0) == ASIG_OK);
    assert(state.calls == calls);
    asig_object_set_add(&self.base, .123456789123);
    asig_mix_process(&self);
    near(self.base.data[0], (asig_sample).123456789123);
    asig_mix_destroy(&self);
    assert(state.live == 0);
    assert(asig_mix_set_inputs(&self, NULL, 0) == ASIG_INVALID_ARGUMENT);
    assert(asig_mix_init(&self, 0, 1, inputs, 4, NULL) == ASIG_INVALID_ARGUMENT);
    asig_mix_destroy(&self);
    assert(asig_mix_init(&self, 8000, 2, inputs, 4, NULL) == ASIG_INVALID_ARGUMENT);
    asig_mix_destroy(&self);
    assert(asig_mix_init(&self, 8000, 0, NULL, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_mix_destroy(&self);
    asig_mix_destroy(NULL);
}

static void test_configuration_scheduling_and_isolation(void)
{
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 8000, 18, 2) == ASIG_OK);
    server.amp = server.last_amp = server.current_amp = 1;
    asig_sample samples[64];
    for (int i = 0; i < 64; i++)
    {
        samples[i] = .25;
    }

    asig_stream input;
    asig_stream_init(&input, 64, samples, NULL, NULL);
    const asig_stream *inputs[] = {&input, &input};
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        asig_mix self;
        assert(asig_mix_init_from_server(&self, &server, inputs, 2, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 16000 : 4000));
        assert(self.base.bufsize == (factor == 2 ? 36 : 9));
        asig_mix_destroy(&self);
    }

    asig_mix self, other;
    assert(asig_mix_init_from_server(&self, &server, inputs, 2, NULL) == ASIG_OK);
    assert(asig_mix_init_from_server(&other, &server, inputs, 1, NULL) == ASIG_OK);
    assert(self.base.data != other.base.data && self.scratch != other.scratch && self.inputs != other.inputs);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &other.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    asig_object_play(&other.base);
    float output[36];
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.data[0] == 0 && other.base.data[0] == .25);
    asig_server_process(&server, output, NULL, NULL);
    assert(output[0] == 0 && output[1] == .5);
    asig_server_process(&server, output, NULL, NULL);
    assert(!self.base.stream.active && other.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.data[0] == .5);
    asig_mix_destroy(&self);
    asig_mix_destroy(&other);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

int main(void)
{
    const double rates[] = {8000, 96000};
    const int frames[] = {1, 7, 64};
    const int counts[] = {0, 1, 3, 12};
    test_failures_and_order();
    test_configuration_scheduling_and_isolation();

    return 0;
}
