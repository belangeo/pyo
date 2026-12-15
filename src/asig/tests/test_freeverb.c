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
#ifdef ASIG_USE_DOUBLE
    assert(fabs(actual - expected) <= 1e-12 * (1 + fabs(expected)));
#else
    assert(fabs(actual - expected) <= 2e-6 * (1 + fabs(expected)));
#endif // ASIG_USE_DOUBLE
}

static void test_analytical_impulse_and_reset(void)
{
    asig_sample input[1] = {1};
    asig_stream source;
    asig_stream_init(&source, 1, input, NULL, NULL);
    asig_freeverb self;
    assert(asig_freeverb_init(&self, 44100, 1, &source, NULL) == ASIG_OK);
    assert(self.comb_samples[0] == 1116);
    assert(asig_freeverb_set_mix(&self, 1, NULL) == ASIG_OK);
    for (int sample = 0; sample <= 1116; sample++)
    {
        asig_freeverb_process(&self);
        near(self.base.data[0], sample == 1116 ? (asig_sample).015 : 0);
        input[0] = 0;
    }

    asig_sample before = self.base.data[0];
    asig_freeverb_reset(&self);
    assert(self.base.data[0] == before);
    assert(self.mix == 1 && self.size == .5 && self.damp == .5);
    for (int sample = 0; sample < 4000; sample++)
    {
        asig_freeverb_process(&self);
        assert(self.base.data[0] == 0);
    }

    input[0] = .2;
    assert(asig_freeverb_set_mix(&self, -INFINITY, NULL) == ASIG_OK);
    asig_freeverb_process(&self);
    near(self.base.data[0], input[0]);
    assert(asig_freeverb_set_mix(&self, .25, NULL) == ASIG_OK);
    asig_freeverb_process(&self);
    near(self.base.data[0], input[0] * (asig_sample)sqrt(.75));
    assert(asig_freeverb_set_mix(&self, NAN, NULL) == ASIG_OK);
    asig_freeverb_process(&self);
    assert(isnan(self.base.data[0]));
    assert(asig_freeverb_set_mix(&self, INFINITY, NULL) == ASIG_OK);
    asig_freeverb_reset(&self);
    input[0] = 0;
    asig_freeverb_process(&self);
    assert(self.base.data[0] == 0);
    asig_freeverb_destroy(&self);
    asig_freeverb_reset(&self);
    asig_freeverb_reset(NULL);
    asig_freeverb_destroy(NULL);
}

static void test_failures(void)
{
    asig_sample input[17] = {0};
    asig_stream source, short_source;
    asig_stream_init(&source, 17, input, NULL, NULL);
    asig_stream_init(&short_source, 1, input, NULL, NULL);
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_freeverb self;
        asig_status status = asig_freeverb_init(&self, 48000, 17, &source, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        if (status == ASIG_OK)
        {
            assert(asig_freeverb_set_input(&self, NULL) == ASIG_INVALID_ARGUMENT);
            assert(asig_freeverb_set_input(&self, &short_source) == ASIG_INVALID_ARGUMENT);
            assert(self.input == &source);
            assert(asig_freeverb_set_size(&self, .3, &short_source) == ASIG_INVALID_ARGUMENT);
            assert(asig_freeverb_set_damp(&self, .3, &short_source) == ASIG_INVALID_ARGUMENT);
            assert(asig_freeverb_set_mix(&self, .3, &short_source) == ASIG_INVALID_ARGUMENT);
            assert(self.size == .5 && self.damp == .5 && self.mix == .5);
            assert(!self.size_stream && !self.damp_stream && !self.mix_stream);
        }

        asig_freeverb_destroy(&self);
        assert(state.live == 0);
    }

    double rates[] = {0, -1, NAN, INFINITY, 1, DBL_MAX, (double)INT_MAX * 1000};
    for (size_t i = 0; i < sizeof(rates) / sizeof(rates[0]); i++)
    {
        asig_freeverb self;
        assert(asig_freeverb_init(&self, rates[i], 17, &source, NULL) == ASIG_INVALID_ARGUMENT);
        asig_freeverb_destroy(&self);
    }

    asig_freeverb self;
    assert(asig_freeverb_init(&self, 48000, 0, &source, NULL) == ASIG_INVALID_ARGUMENT);
    asig_freeverb_destroy(&self);
    assert(asig_freeverb_init(&self, 48000, -1, &source, NULL) == ASIG_INVALID_ARGUMENT);
    asig_freeverb_destroy(&self);
    assert(asig_freeverb_init(&self, 48000, 17, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    asig_freeverb_destroy(&self);
    assert(asig_freeverb_init(NULL, 48000, 17, &source, NULL) == ASIG_INVALID_ARGUMENT);
    asig_allocator invalid = asig_default_allocator();
    invalid.free = NULL;
    assert(asig_freeverb_init(&self, 48000, 17, &source, &invalid) == ASIG_INVALID_ARGUMENT);
    asig_freeverb_destroy(&self);
    invalid = asig_default_allocator();
    self.base.allocator = invalid;
    assert(asig_freeverb_init(&self, 48000, 17, &source, &self.base.allocator) == ASIG_OK);
    asig_freeverb_destroy(&self);
}

static void test_scheduling_snapshot_and_isolation(void)
{
    asig_sample input[34];
    for (int i = 0; i < 34; i++)
    {
        input[i] = .2;
    }

    asig_stream source;
    asig_stream_init(&source, 34, input, NULL, NULL);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 8000, 17, 1) == ASIG_OK);
    asig_freeverb self;
    assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    assert(asig_freeverb_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    assert(self.base.sr == 16000 && self.base.bufsize == 34);
    asig_freeverb_destroy(&self);
    assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
    assert(asig_freeverb_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    assert(self.base.sr == 4000 && self.base.bufsize == 8);
    asig_freeverb_destroy(&self);
    assert(asig_freeverb_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
    asig_freeverb other;
    assert(asig_freeverb_init_from_server(&other, &server, &source, NULL) == ASIG_OK);
    assert(self.storage != other.storage);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &other.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 3, 0, 0);
    asig_object_play(&other.base);
    float output[17];
    asig_server_process(&server, output, NULL, NULL);
    assert(self.comb_pos[0] == 0 && other.comb_pos[0] == 17);
    for (int i = 0; i < 4; i++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active && other.base.stream.active);
    assert(self.comb_pos[0] == 51);
    assert(self.base.data[0] == 0);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.comb_pos[0] == 68);
    int previous = other.comb_pos[0];
    asig_sample previous_output = self.base.data[0];
    asig_freeverb_reset(&self);
    assert(self.base.stream.active && self.base.data[0] == previous_output);
    assert(other.comb_pos[0] == previous);
    assert(self.comb_pos[0] == 0);
    asig_freeverb_destroy(&self);
    assert(server.stream_count == 1);
    asig_server_destroy(&server);
    assert(!other.base.stream.server);
    asig_freeverb_destroy(&other);
}

int main(void)
{
    double rates[] = {100, 8000, 44100, 48000, 192000};
    int frames[] = {1, 7, 64, 97};
    test_analytical_impulse_and_reset();
    test_failures();
    test_scheduling_snapshot_and_isolation();

    return 0;
}
