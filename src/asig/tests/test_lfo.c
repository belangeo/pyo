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

static void test_failures_and_extreme_controls(void)
{
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        uint32_t seed = 123;
        asig_lfo self;
        asig_status status = asig_lfo_init(&self, 96000, 17, 6, &seed, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        if (status != ASIG_OK)
        {
            assert(seed == 123);
        }
        else
        {
            asig_sample sample[1] = {0};
            asig_stream short_stream;
            asig_stream_init(&short_stream, 1, sample, NULL, NULL);
            assert(asig_lfo_set_freq(&self, 10, &short_stream) == ASIG_INVALID_ARGUMENT);
            assert(asig_lfo_set_sharp(&self, .2, &short_stream) == ASIG_INVALID_ARGUMENT);
            assert(self.freq == 100 && self.sharp == .5 && !self.freq_stream && !self.sharp_stream);
            assert(asig_lfo_set_type(&self, -1) == ASIG_INVALID_ARGUMENT);
            assert(asig_lfo_set_type(&self, 8) == ASIG_INVALID_ARGUMENT);
            assert(self.wavetype == 6);
        }

        asig_lfo_destroy(&self);
        assert(state.live == 0);
    }

    asig_lfo self;
    uint32_t seed = 1;
    assert(asig_lfo_init(&self, 96000, 17, -1, &seed, NULL) == ASIG_INVALID_ARGUMENT);
    assert(seed == 1);
    asig_lfo_destroy(&self);
    assert(asig_lfo_init(&self, NAN, 17, 0, &seed, NULL) == ASIG_INVALID_ARGUMENT);
    asig_lfo_destroy(&self);
    assert(asig_lfo_init(&self, 96000, 0, 0, &seed, NULL) == ASIG_INVALID_ARGUMENT);
    asig_lfo_destroy(&self);
    assert(asig_lfo_init(&self, 96000, 17, 6, NULL, NULL) == ASIG_OK);
    assert(!self.random_state && self.sah_current_value == 0 && self.sah_last_value == 0);
    assert(asig_lfo_set_random_state(&self, &seed) == ASIG_OK);
    assert(self.random_state == &seed && seed != 1);
    double frequencies[] = {0, -1, 1e-300, 1e300, INFINITY, -INFINITY, NAN};
    double sharpness[] = {0, 1, -.5, 1.5, INFINITY, -INFINITY, NAN};
    for (int waveform = 0; waveform < 8; waveform++)
    {
        assert(asig_lfo_set_type(&self, waveform) == ASIG_OK);
        for (size_t frequency = 0; frequency < sizeof(frequencies) / sizeof(frequencies[0]); frequency++)
        {
            for (size_t sharp = 0; sharp < sizeof(sharpness) / sizeof(sharpness[0]); sharp++)
            {
                asig_lfo_reset(&self);
                assert(asig_lfo_set_freq(&self, frequencies[frequency], NULL) == ASIG_OK);
                assert(asig_lfo_set_sharp(&self, sharpness[sharp], NULL) == ASIG_OK);
                asig_lfo_process(&self);
            }
        }
    }

    asig_lfo_destroy(&self);
}

static void test_snapshot_scheduling_and_isolation(void)
{
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 8000, 18, 2) == ASIG_OK);
    uint32_t seed = 123;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        asig_lfo self;
        assert(asig_lfo_init_from_server(&self, &server, 0, &seed, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 16000 : 4000));
        assert(self.base.bufsize == (factor == 2 ? 36 : 9));
        asig_lfo_destroy(&self);
    }

    asig_lfo self, other;
    assert(asig_lfo_init_from_server(&self, &server, 6, &seed, NULL) == ASIG_OK);
    assert(asig_lfo_init_from_server(&other, &server, 6, &seed, NULL) == ASIG_OK);
    assert(self.base.data != other.base.data);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &other.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 3, 0, 1);
    asig_object_out(&other.base, 1);
    float output[36];
    asig_server_process(&server, output, NULL, NULL);
    assert(self.pointer_pos == 0 && other.pointer_pos != 0);
    for (int block = 0; block < 3; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active && other.base.stream.active && self.base.data[0] == 0);
    asig_sample phase = self.pointer_pos;
    asig_object_play(&self.base);
    assert(self.pointer_pos == phase);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.pointer_pos != phase);
    asig_lfo_destroy(&self);
    asig_lfo_destroy(&other);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

int main(void)
{
    const double rates[] = {8000, 44100, 96000};
    const int frames[] = {1, 17, 64};
    test_failures_and_extreme_controls();
    test_snapshot_scheduling_and_isolation();

    return 0;
}
