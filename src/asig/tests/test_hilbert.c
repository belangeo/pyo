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
        asig_hilbert self;
        asig_status status = asig_hilbert_init(&self, 8000, 17, &source, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        if (status == ASIG_OK)
        {
            assert(asig_hilbert_set_input(&self, &short_stream) == ASIG_INVALID_ARGUMENT);
            assert(asig_hilbert_set_input(&self, NULL) == ASIG_INVALID_ARGUMENT);
            assert(self.input == &source);
            assert(asig_multi_output_get_output(&self.base, 2) == NULL);
            assert(asig_multi_output_get_output(&self.base, SIZE_MAX) == NULL);
            asig_output view;
            state.remaining = 0;
            assert(asig_output_init(
                &view,
                8000,
                17,
                asig_multi_output_get_output(&self.base, 0),
                &allocator
            ) == ASIG_OUT_OF_MEMORY);
            asig_output_destroy(&view);
        }

        asig_hilbert_destroy(&self);
        assert(state.live == 0);
    }

    asig_hilbert self;
    double rates[] = {0, -1, NAN, INFINITY, 1e-310};
    for (size_t i = 0; i < sizeof(rates) / sizeof(rates[0]); i++)
    {
        assert(asig_hilbert_init(&self, rates[i], 17, &source, NULL) == ASIG_INVALID_ARGUMENT);
        asig_hilbert_destroy(&self);
    }

    assert(asig_hilbert_init(&self, 8000, 0, &source, NULL) == ASIG_INVALID_ARGUMENT);
    asig_hilbert_destroy(&self);
    assert(asig_hilbert_init(&self, 8000, 17, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    asig_hilbert_destroy(&self);
    assert(asig_hilbert_init(NULL, 8000, 17, &source, NULL) == ASIG_INVALID_ARGUMENT);
    asig_hilbert_destroy(NULL);
}

static void test_scheduling_and_snapshots(void)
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
    assert(asig_server_configure(&server, 8000, 18, 2) == ASIG_OK);
    asig_hilbert self, other;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_hilbert_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 16000 : 4000));
        assert(self.base.bufsize == (factor == 2 ? 36 : 9));
        asig_hilbert_destroy(&self);
    }

    assert(asig_hilbert_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
    assert(asig_hilbert_init_from_server(&other, &server, &source, NULL) == ASIG_OK);
    assert(self.base.samples != other.base.samples);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_output real, imag;
    assert(asig_output_init(&real, 8000, 18, asig_multi_output_get_output(&self.base, 0), NULL) == ASIG_OK);
    assert(asig_output_init(&imag, 8000, 18, asig_multi_output_get_output(&self.base, 1), NULL) == ASIG_OK);
    assert(asig_server_add(&server, &real.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &imag.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 3, 0, 0);
    asig_object_out(&real.base, 0);
    asig_object_out(&imag.base, 1);
    float output[36];
    asig_server_process(&server, output, NULL, NULL);
    assert(self.x1[0] == 0 && other.x1[0] == 0);
    for (int i = 0; i < 18; i++)
    {
        assert(real.base.data[i] == 0 && imag.base.data[i] == 0);
    }

    for (int block = 0; block < 3; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active && real.base.stream.active && imag.base.stream.active);
    asig_sample memory = self.y1[0];
    asig_sample previous[36];
    memcpy(previous, self.base.samples, sizeof(previous));
    asig_server_process(&server, output, NULL, NULL);
    assert(self.y1[0] == memory && memcmp(previous, self.base.samples, sizeof(previous)) == 0);
    asig_object_stop(&real.base);
    asig_stream_start(&self.base.stream, 0, 0, 0, 0);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.y1[0] != memory);
    assert(!real.base.stream.active && imag.base.stream.active);
    assert(real.base.data[0] == 0);
    asig_output_destroy(&real);
    asig_output_destroy(&imag);
    asig_hilbert_destroy(&self);
    asig_hilbert_destroy(&other);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

int main(void)
{
    const double rates[] = {8000, 44100, 48000, 192000, 5512.5};
    const int frames[] = {1, 17, 64, 512};
    test_failures_and_limits();
    test_scheduling_and_snapshots();

    return 0;
}
