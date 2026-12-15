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

static void test_allocations_and_updates(void)
{
    asig_sample samples[64] = {0};
    asig_stream input;
    asig_stream_init(&input, 64, samples, NULL, NULL);
    double sequence[] = {1, 2};
    allocation_state state = {0};
    asig_allocator allocator = {&state, allocate, resize, release};
    for (int failure = 0; failure < 6; failure++)
    {
        asig_seqer seq;
        state.remaining = failure;
        assert(asig_seqer_init(&seq, 8000, 64, 2, sequence, 2, &allocator) ==
               (failure < 3 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_seqer_destroy(&seq);
        asig_seqer_destroy(&seq);
        assert(state.live == 0);
        asig_clouder cloud;
        state.remaining = failure;
        assert(asig_clouder_init(&cloud, 8000, 64, 2, NULL, &allocator) ==
               (failure < 2 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_clouder_destroy(&cloud);
        assert(state.live == 0);
        asig_beater beat;
        uint32_t seed = 12345;
        state.remaining = failure;
        assert(asig_beater_init(&beat, 8000, 64, 2, 8, 80, 50, 30, &seed, &allocator) ==
               (failure < 3 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        if (failure < 3)
        {
            assert(seed == 12345);
        }

        asig_beater_destroy(&beat);
        assert(state.live == 0);
        asig_trig_burster burst;
        state.remaining = failure;
        assert(asig_trig_burster_init(&burst, 8000, 64, 2, &input, .01, 3, 1, 1, &allocator) ==
               (failure < 5 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_trig_burster_destroy(&burst);
        assert(state.live == 0);
    }

    asig_seqer seq;
    state.remaining = 100;
    assert(asig_seqer_init(&seq, 8000, 64, 2, sequence, 2, &allocator) == ASIG_OK);
    double *active = seq.seq, *pending = seq.pending_seq;
    state.remaining = 0;
    assert(asig_seqer_set_seq(&seq, sequence, 2) == ASIG_OUT_OF_MEMORY);
    assert(seq.seq == active && seq.pending_seq == pending && seq.seqsize == 2 && !seq.newseq);
    assert(asig_seqer_set_seq(&seq, sequence, 0) == ASIG_INVALID_ARGUMENT);
    assert(asig_seqer_set_time(&seq, NAN, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_seqer_set_speed(&seq, INFINITY, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_seqer_get_output(&seq, 1, 0) == NULL && asig_seqer_get_output(&seq, 0, 2) == NULL);
    asig_seq view;
    state.remaining = 0;
    assert(asig_seq_init(&view, &seq, 0, &allocator) == ASIG_OUT_OF_MEMORY);
    asig_seq_destroy(&view);
    assert(asig_seq_init(&view, &seq, 2, NULL) == ASIG_INVALID_ARGUMENT);
    asig_seq_destroy(&view);
    asig_seqer_destroy(&seq);
    assert(state.live == 0);
    asig_trig trig;
    assert(asig_trig_init(&trig, 8000, 7, NULL) == ASIG_OK);
    asig_trig_process(&trig);
    assert(trig.base.data[0] == 1 && trig.base.data[1] == 0);
    asig_object_set_add(&trig.base, .1);
    asig_trig_process(&trig);
    near(trig.base.data[0], .1);
    near(trig.base.data[1], .1);
    asig_trig_process(&trig);
    near(trig.base.data[0], .1);
    near(trig.base.data[1], (asig_sample).1 + (asig_sample).1);
    asig_trig_arm(&trig);
    asig_trig_process(&trig);
    near(trig.base.data[0], 1 + (asig_sample).1);
    asig_trig_destroy(&trig);
}

static void test_configuration_and_completion(void)
{
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 8000, 18, 2) == ASIG_OK);
    asig_sample samples[64] = {0};
    asig_stream input;
    asig_stream_init(&input, 64, samples, NULL, NULL);
    double sequence[] = {1};
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        asig_seqer seq;
        asig_clouder cloud;
        asig_beater beat;
        asig_trig_burster burst;
        asig_trig trig;
        assert(asig_seqer_init_from_server(&seq, &server, 2, sequence, 1, NULL) == ASIG_OK);
        assert(asig_clouder_init_from_server(&cloud, &server, 2, NULL, NULL) == ASIG_OK);
        assert(asig_beater_init_from_server(&beat, &server, 2, 8, 80, 50, 30, NULL, NULL) == ASIG_OK);
        assert(asig_trig_burster_init_from_server(&burst, &server, 2, &input, .01, 3, 1, 1, NULL) == ASIG_OK);
        assert(asig_trig_init_from_server(&trig, &server, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        double rate = factor == 2 ? 16000 : 4000;
        int frames = factor == 2 ? 36 : 9;
        assert(seq.base.sr == rate && seq.base.bufsize == frames);
        assert(cloud.base.sr == rate && cloud.base.bufsize == frames);
        assert(beat.base.sr == rate && beat.base.bufsize == frames);
        assert(burst.base.sr == rate && burst.base.bufsize == frames);
        assert(trig.base.sr == rate && trig.base.bufsize == frames);
        asig_seq view;
        assert(asig_seq_init(&view, &seq, 1, NULL) == ASIG_OK);
        assert(view.output.base.sr == rate && view.output.base.bufsize == frames);
        assert(asig_server_add(&server, &seq.base.stream) == ASIG_OK);
        assert(asig_server_add(&server, &view.output.base.stream) == ASIG_OK);
        asig_stream_start(&seq.base.stream, 0, 0, 0, 0);
        asig_object_play(&view.output.base);
        float output[36];
        asig_server_process(&server, output, NULL, NULL);
        assert(seq.base.samples[0] == 1);
        assert(view.output.base.data[0] == seq.base.samples[frames]);
        asig_seq_destroy(&view);
        asig_seqer_destroy(&seq);
        asig_clouder_destroy(&cloud);
        asig_beater_destroy(&beat);
        asig_trig_burster_destroy(&burst);
        asig_trig_destroy(&trig);
        assert(server.stream_count == 0);
    }

    asig_seqer seq;
    assert(asig_seqer_init(&seq, 8000, 7, 1, sequence, 1, NULL) == ASIG_OK);
    asig_seqer_set_onlyonce(&seq, 1);
    asig_stream_start(&seq.base.stream, 0, 0, 0, 0);
    asig_seqer_process(&seq);
    assert(seq.to_stop && seq.base.stream.active && seq.base.samples[0] == 1);
    asig_seqer_process(&seq);
    assert(!seq.to_stop && !seq.base.stream.active && seq.base.samples[0] == 0);
    asig_seqer_destroy(&seq);
    asig_beater beat;
    assert(asig_beater_init(&beat, 8000, 7, 1, 1, 80, 50, 30, NULL, NULL) == ASIG_OK);
    asig_beater_set_onlyonce(&beat, 1);
    asig_stream_start(&beat.base.stream, 0, 0, 0, 0);
    asig_beater_process(&beat);
    assert(beat.to_stop && beat.base.stream.active);
    asig_beater_process(&beat);
    assert(!beat.to_stop && !beat.base.stream.active);
    asig_beater_restart(&beat);
    assert(!beat.to_stop && beat.current_time == -1);
    assert(asig_beater_set_taps(&beat, 65) == ASIG_INVALID_ARGUMENT);
    assert(asig_beater_set_weights(&beat, INT_MAX, 0, 0) == ASIG_INVALID_ARGUMENT);
    assert(asig_beater_recall(&beat, 32) == ASIG_INVALID_ARGUMENT);
    assert(asig_beater_recall(&beat, 0) == ASIG_INVALID_ARGUMENT);
    const int presets[1][65] = {{1, 1}};
    assert(asig_beater_set_presets(&beat, presets, 1) == ASIG_OK);
    assert(asig_beater_recall(&beat, 0) == ASIG_OK);
    asig_beater_destroy(&beat);
    asig_server_destroy(&server);
}

int main(void)
{
    const int frames[] = {1, 7, 64};
    test_allocations_and_updates();
    test_configuration_and_completion();

    return 0;
}
