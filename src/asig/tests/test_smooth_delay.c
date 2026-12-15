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

#include "smooth_delay.h"

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Track native allocations and inject each owned allocation failure. */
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
        state->live--;
        free(pointer);
    }
}

static void test_validation_and_allocations(void)
{
    asig_sample data[17] = {0};
    asig_stream input, short_input;
    asig_stream_init(&input, 17, data, NULL, NULL);
    asig_stream_init(&short_input, 16, data, NULL, NULL);
    asig_smooth_delay self;
    assert(asig_smooth_delay_init(NULL, 48000, 17, &input, 0.01, 1, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_smooth_delay_init(&self, 48000, 17, NULL, 0.01, 1, NULL) == ASIG_INVALID_ARGUMENT);
    asig_smooth_delay_destroy(&self);
    assert(asig_smooth_delay_init(&self, 48000, 17, &short_input, 0.01, 1, NULL) == ASIG_INVALID_ARGUMENT);
    asig_smooth_delay_destroy(&self);
    assert(asig_smooth_delay_init(&self, 48000, 0, &input, 0.01, 1, NULL) == ASIG_INVALID_ARGUMENT);
    asig_smooth_delay_destroy(&self);
    const double bad[] = {0, -1, NAN, INFINITY, DBL_MAX};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i)
    {
        assert(asig_smooth_delay_init(&self, bad[i], 17, &input, 0.01, 1, NULL) == ASIG_INVALID_ARGUMENT);
        asig_smooth_delay_destroy(&self);
        assert(asig_smooth_delay_init(&self, 48000, 17, &input, 0.01, bad[i], NULL) == ASIG_INVALID_ARGUMENT);
        asig_smooth_delay_destroy(&self);
    }

    assert(asig_smooth_delay_init(&self, 48000, 17, &input, NAN, 1, NULL) == ASIG_INVALID_ARGUMENT);
    asig_smooth_delay_destroy(&self);
    assert(asig_smooth_delay_init(&self, 48000, 17, &input, INFINITY, 1, NULL) == ASIG_INVALID_ARGUMENT);
    asig_smooth_delay_destroy(&self);
    assert(asig_smooth_delay_init(&self, 48000, 17, &input, 0.01, 0.1 / 48000, NULL) == ASIG_INVALID_ARGUMENT);
    asig_smooth_delay_destroy(&self);
    assert(asig_smooth_delay_init(&self, 1e-30, 17, &input, 0, 1e30, NULL) == ASIG_INVALID_ARGUMENT);
    asig_smooth_delay_destroy(&self);
    allocation_state state = {0};
    asig_allocator allocator = {&state, allocate, resize, release};
    for (int fail = 1; fail <= 2; ++fail)
    {
        state.calls = 0;
        state.fail_at = fail;
        assert(asig_smooth_delay_init(&self, 48000, 17, &input, 0.01, 1, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_smooth_delay_destroy(&self);
        asig_smooth_delay_destroy(&self);
        assert(state.live == 0);
    }

    state.fail_at = 0;
    assert(asig_smooth_delay_init(&self, 48000, 17, &input, -0.01, 0.01, &allocator) == ASIG_OK);
    assert(!self.base.stream.active && !self.base.stream.server && self.current == 1);
    assert(self.delay == 0.25 && self.feedback == 0 && self.amp1 == 0 && self.amp2 == 1);
    assert(asig_smooth_delay_set_input(&self, &short_input) == ASIG_INVALID_ARGUMENT);
    assert(asig_smooth_delay_set_input(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(asig_smooth_delay_set_delay_stream(&self, &short_input) == ASIG_INVALID_ARGUMENT);
    assert(asig_smooth_delay_set_feedback_stream(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(asig_smooth_delay_set_delay(&self, NAN) == ASIG_INVALID_ARGUMENT);
    assert(asig_smooth_delay_set_delay(&self, INFINITY) == ASIG_OK);
    assert(asig_smooth_delay_set_delay(&self, -INFINITY) == ASIG_OK);
    assert(asig_smooth_delay_set_crossfade(&self, NAN) == ASIG_INVALID_ARGUMENT);
    assert(asig_smooth_delay_set_crossfade(&self, DBL_MAX) == ASIG_INVALID_ARGUMENT);
    assert(asig_smooth_delay_set_crossfade(&self, -INFINITY) == ASIG_INVALID_ARGUMENT);
    assert(asig_smooth_delay_set_crossfade(&self, -0.1) == ASIG_OK);
    int calls = state.calls;
    asig_smooth_delay_process(&self);
    assert(state.calls == calls);
    asig_smooth_delay_destroy(&self);
    assert(state.live == 0);
    asig_smooth_delay_destroy(NULL);
    asig_smooth_delay_reset(NULL);
}

/* Combined expressions independently mirror the nine established output arithmetic modes. */

static void test_audio_nan_and_ieee_feedback(void)
{
    asig_sample data[1] = {0.2};
    asig_sample delays[1] = {NAN};
    asig_stream input, delay;
    asig_stream_init(&input, 1, data, NULL, NULL);
    asig_stream_init(&delay, 1, delays, NULL, NULL);
    asig_smooth_delay self;
    assert(asig_smooth_delay_init(&self, 48000, 1, &input, 0, 0.01, NULL) == ASIG_OK);
    assert(asig_smooth_delay_set_delay_stream(&self, &delay) == ASIG_OK);
    asig_smooth_delay_process(&self);
    assert(self.sampdel == 1 && self.sampdel1 == (asig_sample)(self.one_over_sr * self.base.sr));
    assert(isfinite(self.base.data[0]));
    assert(asig_smooth_delay_set_delay_stream(&self, NULL) == ASIG_OK);
    assert(self.delay == 0.25);
    assert(asig_smooth_delay_set_feedback(&self, NAN) == ASIG_OK);
    asig_smooth_delay_process(&self);
    assert(isnan(self.buffer[(self.in_count + self.size - 1) % self.size]));
    asig_smooth_delay_destroy(&self);
}

static void test_server_lifetimes(void)
{
    asig_sample data[34] = {0};
    asig_stream input;
    asig_stream_init(&input, 34, data, NULL, NULL);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 17, 1) == ASIG_OK);
    assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    asig_smooth_delay self;
    assert(asig_smooth_delay_init_from_server(&self, &server, &input, 0.01, 0.1, NULL) == ASIG_OK);
    assert(self.base.sr == 96000 && self.base.bufsize == 34);
    asig_server_end_resampling(&server);
    assert(self.base.sr == 96000 && self.base.bufsize == 34);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_smooth_delay_destroy(&self);
    assert(server.stream_count == 0);
    assert(asig_smooth_delay_init_from_server(&self, &server, &input, 0.01, 0.1, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 0, 0, 0);
    float output[17];
    asig_server_process(&server, output, NULL, NULL);
    assert(self.in_count == 0);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.in_count == 17);
    asig_object_stop(&self.base);
    asig_object_play(&self.base);
    assert(self.in_count == 17);
    asig_server_destroy(&server);
    assert(self.base.stream.server == NULL);
    asig_smooth_delay_destroy(&self);
}

int main(void)
{
    test_validation_and_allocations();

    test_audio_nan_and_ieee_feedback();
    test_server_lifetimes();
    puts("SmoothDelay: modes, reset, arithmetic, allocation and scheduling passed");

    return 0;
}
