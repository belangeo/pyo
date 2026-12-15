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

#include "asig.h"

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <math.h>
#include <assert.h>
#include <limits.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

/* Allocation counter and exhaustive failure injection. */
typedef struct
{
    int remaining, live, calls;
} allocation_state;

static void *allocate(void *context, size_t bytes)
{
    allocation_state *state = context;
    state->calls++;
    if (state->remaining-- == 0)
    {
        return NULL;
    }

    void *data = malloc(bytes);
    if (data)
    {
        state->live++;
    }

    return data;
}

static void *resize(void *context, void *data, size_t bytes)
{
    if (!data)
    {
        return allocate(context, bytes);
    }

    allocation_state *state = context;
    state->calls++;
    if (state->remaining-- == 0)
    {
        return NULL;
    }

    return realloc(data, bytes);
}

static void release(void *context, void *data)
{
    allocation_state *state = context;
    if (data)
    {
        state->live--;
        free(data);
    }
}

static void near(double a, double b, int frequency)
{
#ifdef ASIG_USE_DOUBLE
    double tolerance = frequency ? 1e-6 : 1e-10;
#else
    double tolerance = frequency ? .1 : 2e-4;
#endif // ASIG_USE_DOUBLE
    if (!(fabs(a-b) <= tolerance * (1 + (frequency ? 0 : fabs(b)))))
    {
        fprintf(stderr, "comparison failed: actual %.17g expected %.17g frequency %d\n", a, b, frequency);
        abort();
    }
}

static void test_failures_and_validation(void)
{
    assert(!asig_pv_stream_size_is_valid(0, 16, 4));
    assert(!asig_pv_stream_size_is_valid(7, 4, 4));
    assert(!asig_pv_stream_size_is_valid(7, 16, 3));
    assert(!asig_pv_stream_size_is_valid(7, 16, 32));
    assert(!asig_pv_stream_size_is_valid(7, INT_MAX, 4));
    asig_sample samples[7] = {0};
    asig_stream source;
    asig_stream_init(&source, 7, samples, NULL, NULL);
    for (int failure = 0; failure < 9; failure++)
    {
        allocation_state state = {failure, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_pv_anal a;
        asig_status status = asig_pv_anal_init(&a, 48000, 7, &source, 16, 4, ASIG_WINDOW_HANN, &allocator);
        if (status == ASIG_OK)
        {
            const asig_pv_stream *descriptor = &a.base.pv;
            asig_sample *storage = a.storage, *frames = a.base.samples;
            for (int allocation = 0; allocation < 4; allocation++)
            {
                state.remaining = allocation;
                assert(asig_pv_anal_set_size(&a, 32, 4) == ASIG_OUT_OF_MEMORY);
                assert(a.storage == storage && a.base.samples == frames && a.size == 16);
            }
            int calls = state.calls;
            assert(asig_pv_anal_process(&a) == ASIG_OK);
            assert(state.calls == calls);
            state.remaining = 100;
            assert(asig_pv_anal_set_size(&a, 32, 8) == ASIG_OK);
            assert(descriptor == &a.base.pv && asig_pv_stream_is_valid(descriptor, 48000, 7));
        }
        else { assert(status == ASIG_OUT_OF_MEMORY); }
        asig_pv_anal_destroy(&a);
        asig_pv_anal_destroy(&a);
        assert(state.live == 0);
    }

    asig_pv_anal a;
    assert(asig_pv_anal_init(&a, 48000, 7, &source, 16, 4, ASIG_WINDOW_HANN, NULL) == ASIG_OK);
    for (int failure = 0; failure < 9; failure++)
    {
        allocation_state state = {failure, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_pv_verb verb;
        asig_status status = asig_pv_verb_init(&verb, 48000, 7, &a.base.pv, &allocator);
        if (status == ASIG_OK)
        {
            int calls = state.calls;
            assert(asig_pv_verb_process(&verb) == ASIG_OK);
            assert(state.calls == calls);
        }
        else { assert(status == ASIG_OUT_OF_MEMORY); }
        asig_pv_verb_destroy(&verb);
        asig_pv_verb_destroy(&verb);
        assert(state.live == 0);
        state = (allocation_state){failure, 0, 0};
        asig_pv_synth synth;
        status = asig_pv_synth_init(&synth, 48000, 7, &a.base.pv, ASIG_WINDOW_HANN, &allocator);
        if (status == ASIG_OK)
        {
            int calls = state.calls;
            assert(asig_pv_synth_process(&synth) == ASIG_OK);
            assert(state.calls == calls);
            a.base.pv.count[0] = -1;
            assert(asig_pv_synth_process(&synth) == ASIG_INVALID_ARGUMENT);
            assert(synth.base.data[0] == 0);
            a.base.pv.count[0] = 12;
        }
        else { assert(status == ASIG_OUT_OF_MEMORY); }
        asig_pv_synth_destroy(&synth);
        asig_pv_synth_destroy(&synth);
        assert(state.live == 0);
    }

    allocation_state state = {100, 0, 0};
    asig_allocator allocator = {&state, allocate, resize, release};
    asig_pv_verb verb;
    asig_pv_synth synth;
    assert(asig_pv_verb_init(&verb, 48000, 7, &a.base.pv, &allocator) == ASIG_OK);
    assert(asig_pv_synth_init(&synth, 48000, 7, &verb.base.pv, ASIG_WINDOW_HANN, &allocator) == ASIG_OK);
    assert(asig_pv_anal_set_size(&a, 32, 4) == ASIG_OK);
    asig_sample *history = verb.history, *storage = synth.storage;
    for (int allocation = 0; allocation < 4; allocation++)
    {
        state.remaining = allocation;
        assert(asig_pv_verb_prepare_input(&verb, &a.base.pv) == ASIG_OUT_OF_MEMORY);
        assert(verb.history == history && !verb.base.pv.valid);
    }
    assert(asig_pv_verb_process(&verb) == ASIG_INVALID_ARGUMENT);
    assert(!verb.base.pv.valid);
    assert(asig_pv_synth_process(&synth) == ASIG_INVALID_ARGUMENT);
    assert(synth.storage == storage);
    state.remaining = 100;
    assert(asig_pv_verb_prepare_input(&verb, &a.base.pv) == ASIG_OK);
    assert(asig_pv_verb_process(&verb) == ASIG_OK);
    state.remaining = 0;
    assert(asig_pv_synth_prepare_input(&synth, &verb.base.pv) == ASIG_OUT_OF_MEMORY);
    assert(synth.storage == storage && synth.base.data[0] == 0);
    state.remaining = 100;
    assert(asig_pv_synth_prepare_input(&synth, &verb.base.pv) == ASIG_OK);
    assert(asig_pv_synth_process(&synth) == ASIG_OK);
    asig_pv_synth_destroy(&synth);
    asig_pv_verb_destroy(&verb);
    assert(state.live == 0);
    asig_pv_anal_destroy(&a);
}

/* Observe exact notification positions without retaining borrowed frame rows. */
typedef struct
{
    int calls;
    int bins;
    int offset;
} frame_observer;

static void observe_frame(void *object, const asig_sample *magnitudes,
    const asig_sample *frequencies, int bins, int offset)
{
    frame_observer *observer = object;
    assert(magnitudes && frequencies);
    observer->calls++;
    observer->bins = bins;
    observer->offset = offset;
}

static void test_dc_nyquist_and_impulse(void)
{
    for (int size = 8; size <= 16; size *= 2)
    {
        for (int pattern = 0; pattern < 3; pattern++)
        {
            asig_sample samples[16] = {0};
            for (int i = 0; i < size; i++)
            {
                samples[i] = pattern == 0 ? (asig_sample).25 :
                    pattern == 1 ? (i % 2 ? (asig_sample)-.25 : (asig_sample).25) : (i == 0 ? 1 : 0);
            }
            asig_stream source;
            asig_stream_init(&source, size, samples, NULL, NULL);
            asig_pv_anal analysis;
            asig_pv_synth synthesis;
            frame_observer observer = {0};
            assert(asig_pv_anal_init(&analysis, 48000, size, &source, size, 1, ASIG_WINDOW_RECTANGULAR, NULL) == ASIG_OK);
            assert(asig_pv_synth_init(&synthesis, 48000, size, &analysis.base.pv, ASIG_WINDOW_RECTANGULAR, NULL) == ASIG_OK);
            asig_pv_anal_set_frame_hook(&analysis, observe_frame, &observer);
            assert(asig_pv_anal_process(&analysis) == ASIG_OK);
            assert(observer.calls == 1 && observer.bins == size/2 && observer.offset == size-1);
            for (int k = 0; k < size/2; k++)
            {
                double expected = pattern == 0 ? (k == 0 ? .25 : 0) : pattern == 1 ? 0 : 1.0 / size;
                near(analysis.base.pv.magn[0][k], expected, 0);
            }
            assert(asig_pv_synth_process(&synthesis) == ASIG_OK);
            assert(asig_pv_synth_process(&synthesis) == ASIG_OK);
            for (int i = 0; i < size; i++)
            {
                double expected = pattern == 0 ? .25 : pattern == 1 ? 0 :
                    (i == 0 ? 1-1.0/size : (i % 2 ? 1.0/size : -1.0/size));
                near(synthesis.base.data[i], expected, 0);
            }
            asig_pv_synth_destroy(&synthesis);
            asig_pv_anal_destroy(&analysis);
        }
    }
}

int main(void)
{

    test_dc_nyquist_and_impulse();
    test_failures_and_validation();
    return 0;
}
