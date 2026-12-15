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

static void test_limits_replacement_and_failures(void)
{
    asig_sample capture[36];
    for (int i = 0; i < 36; i++)
    {
        capture[i] = i + .25;
    }

    asig_input_buffer source;
    assert(asig_input_buffer_set(&source, capture, 18, 2) == ASIG_OK);
    assert(asig_input_buffer_set(&source, NULL, -1, 2) == ASIG_INVALID_ARGUMENT);
    assert(asig_input_buffer_set(&source, NULL, 18, -1) == ASIG_INVALID_ARGUMENT);
    assert(source.data == capture && source.frames == 18 && source.channels == 2);
    assert(asig_input_buffer_set(NULL, capture, 18, 2) == ASIG_INVALID_ARGUMENT);
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_input self;
        asig_status status = asig_input_init(&self, 8000, 17, &source, 1, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        if (status == ASIG_OK)
        {
            assert(asig_input_set_source(&self, NULL) == ASIG_INVALID_ARGUMENT);
            assert(self.input == &source && self.input_channels == 2);
        }

        asig_input_destroy(&self);
        assert(state.live == 0);
    }

    asig_input self;
    assert(asig_input_init(&self, 8000, 17, &source, 1, NULL) == ASIG_OK);
    asig_object_set_add(&self.base, .5);
    assert(asig_input_buffer_set(&source, capture, 3, 2) == ASIG_OK);
    asig_input_process(&self);
    for (int i = 0; i < 17; i++)
    {
        near(self.base.data[i], i < 3 ? capture[i * 2 + 1] + .5 : .5);
    }

    assert(asig_input_buffer_set(&source, capture, 18, 1) == ASIG_OK);
    asig_input_process(&self);
    for (int i = 0; i < 17; i++)
    {
        near(self.base.data[i], .5);
    }

    asig_input_buffer_clear(&source);
    asig_input_process(&self);
    assert(self.base.data[0] == .5);
    assert(asig_input_buffer_set(&source, capture, 18, 2) == ASIG_OK);
    asig_input_process(&self);
    near(self.base.data[0], capture[1] + .5);
    asig_input_buffer other;
    assert(asig_input_buffer_set(&other, capture, 36, 1) == ASIG_OK);
    assert(asig_input_set_source(&self, &other) == ASIG_OK);
    assert(self.input_channels == 1);
    asig_input_process(&self);
    near(self.base.data[0], capture[1] + 1);
    asig_input_destroy(&self);
    assert(asig_input_init(&self, 8000, 17, NULL, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_input_destroy(&self);
    assert(asig_input_init(&self, NAN, 17, &source, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_input_destroy(&self);
    assert(asig_input_init(&self, 8000, 0, &source, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_input_destroy(&self);
    assert(asig_input_init(NULL, 8000, 17, &source, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_input_destroy(NULL);
    asig_input_buffer_clear(NULL);
}

static void test_snapshot_scheduling_and_isolation(void)
{
    asig_sample capture[36];
    for (int i = 0; i < 36; i++)
    {
        capture[i] = i + .25;
    }

    asig_input_buffer source;
    assert(asig_input_buffer_set(&source, capture, 18, 2) == ASIG_OK);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 8000, 18, 2) == ASIG_OK);
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        asig_input self;
        assert(asig_input_init_from_server(&self, &server, &source, 0, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 16000 : 4000));
        assert(self.base.bufsize == (factor == 2 ? 36 : 9));
        asig_input_process(&self);
        for (int i = 0; i < self.base.bufsize; i++)
        {
            near(self.base.data[i], i < 18 ? capture[i * 2] : 0);
        }

        asig_input_destroy(&self);
    }

    asig_input self, other;
    assert(asig_input_init_from_server(&self, &server, &source, 0, NULL) == ASIG_OK);
    assert(asig_input_init_from_server(&other, &server, &source, 1, NULL) == ASIG_OK);
    assert(self.base.data != other.base.data);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &other.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 3, 0, 1);
    asig_object_out(&other.base, 1);
    float output[36];
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.data[0] == 0 && other.base.data[0] == capture[1]);
    for (int block = 0; block < 3; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active && other.base.stream.active && self.base.data[0] == 0);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.data[0] == capture[0]);
    asig_input_destroy(&self);
    asig_input_destroy(&other);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

int main(void)
{
    const int frame_counts[] = {1, 17, 64, 512};
    test_limits_replacement_and_failures();
    test_snapshot_scheduling_and_isolation();

    return 0;
}
