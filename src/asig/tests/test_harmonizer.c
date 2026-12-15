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

static void test_failures_and_limits(void)
{
    asig_sample input[17] = {0};
    asig_stream source, short_stream;
    asig_stream_init(&source, 17, input, NULL, NULL);
    asig_stream_init(&short_stream, 1, input, NULL, NULL);
    for (int fail = 0; fail < 5; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_harmonizer self;
        asig_status status = asig_harmonizer_init(&self, 8000, 17, &source, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        if (status == ASIG_OK)
        {
            assert(asig_harmonizer_set_input(&self, &short_stream) == ASIG_INVALID_ARGUMENT);
            assert(self.input == &source);
            assert(asig_harmonizer_set_transpo(&self, 5, &short_stream) == ASIG_INVALID_ARGUMENT);
            assert(self.transpo == -7 && !self.transpo_stream);
            assert(asig_harmonizer_set_feedback(&self, .9, &short_stream) == ASIG_INVALID_ARGUMENT);
            assert(self.feedback == 0 && !self.feedback_stream);
            asig_sample window = self.winsize;
            assert(asig_harmonizer_set_winsize(&self, 0) == ASIG_INVALID_ARGUMENT);
            assert(asig_harmonizer_set_winsize(&self, -1) == ASIG_INVALID_ARGUMENT);
            assert(asig_harmonizer_set_winsize(&self, 2) == ASIG_INVALID_ARGUMENT);
            assert(asig_harmonizer_set_winsize(&self, NAN) == ASIG_INVALID_ARGUMENT);
            assert(asig_harmonizer_set_winsize(&self, INFINITY) == ASIG_INVALID_ARGUMENT);
            assert(self.winsize == window);
        }

        asig_harmonizer_destroy(&self);
        assert(state.live == 0);
    }

    double rates[] = {0, -1, NAN, INFINITY, (double)INT_MAX};
    asig_harmonizer self;
    for (size_t i = 0; i < sizeof(rates) / sizeof(rates[0]); i++)
    {
        assert(asig_harmonizer_init(&self, rates[i], 17, &source, NULL) == ASIG_INVALID_ARGUMENT);
        asig_harmonizer_destroy(&self);
    }

    assert(asig_harmonizer_init(&self, 8000, 0, &source, NULL) == ASIG_INVALID_ARGUMENT);
    asig_harmonizer_destroy(&self);
    assert(asig_harmonizer_init(&self, 8000, 17, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    asig_harmonizer_destroy(&self);
    assert(asig_harmonizer_init(&self, 8000.5, 17, &source, NULL) == ASIG_OK);
    double shifts[] = {-1e300, 1e300, NAN, INFINITY, -INFINITY, -240, 240, 0};
    for (size_t i = 0; i < sizeof(shifts) / sizeof(shifts[0]); i++)
    {
        assert(asig_harmonizer_set_transpo(&self, shifts[i], NULL) == ASIG_OK);
        assert(asig_harmonizer_set_winsize(&self, 1e-30) == ASIG_OK);
        for (int block = 0; block < 600; block++)
        {
            asig_harmonizer_process(&self);
            assert(isfinite(self.pointer_pos) && self.pointer_pos >= 0 && self.pointer_pos < 1);
        }
    }

    asig_harmonizer_destroy(&self);
}

static void test_scheduling_snapshot_and_isolation(void)
{
    asig_sample input[36];
    for (int i = 0; i < 36; i++)
    {
        input[i] = .2;
    }

    asig_stream source;
    asig_stream_init(&source, 36, input, NULL, NULL);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 8000, 18, 1) == ASIG_OK);
    asig_harmonizer self, other;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_harmonizer_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 16000 : 4000));
        assert(self.base.bufsize == (factor == 2 ? 36 : 9));
        asig_harmonizer_destroy(&self);
    }

    assert(asig_harmonizer_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
    assert(asig_harmonizer_init_from_server(&other, &server, &source, NULL) == ASIG_OK);
    assert(self.buffer != other.buffer);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &other.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 3, 0, 0);
    asig_object_play(&other.base);
    float output[18];
    asig_server_process(&server, output, NULL, NULL);
    assert(self.in_count == 0 && other.in_count == 18);
    for (int i = 0; i < 4; i++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active && other.base.stream.active);
    assert(self.in_count == 54);
    assert(self.base.data[0] == 0);
    asig_sample phase = self.pointer_pos;
    asig_object_play(&self.base);
    assert(self.pointer_pos == phase);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.in_count == 72);
    asig_harmonizer_destroy(&self);
    asig_harmonizer_destroy(&other);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

int main(void)
{
    const double rates[] = {8000, 44100, 48000};
    const double shifts[] = {-24, -7, 0, 12};
    const double windows[] = {.001, .043, .37, 1};
    test_failures_and_limits();
    test_scheduling_snapshot_and_isolation();

    return 0;
}
