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

#include "wg_verb.h"
#include "st_reverb.h"
#include "st_rev.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Compare persistent tails while reporting the first differing sample. */
static void compare(const asig_sample *actual, const asig_sample *expected, int frames)
{
    for (int i = 0; i < frames; i++)
    {
        if (actual[i] != expected[i])
        {
            fprintf(stderr, "sample %d: %.17g != %.17g\n", i, (double)actual[i], (double)expected[i]);
        }

        assert(actual[i] == expected[i]);
    }
}

/* Every numerical/audio dispatch combination uses independent original loops. */

/* Allocator counters support transactional failure and render-allocation checks. */
typedef struct
{
    int calls;
    int fail_at;
    int live;
} allocation_state;

/* Fail one chosen allocation, retaining ownership accounting. */
static void * tracked_alloc(void *context, size_t bytes)
{
    allocation_state * state = context;
    state->calls++;
    if (state->calls == state->fail_at)
    {
        return NULL;
    }

    void *result = malloc(bytes);
    state->live += result != NULL;

    return result;
}

/* Reallocation is unused by these utility processors. */
static void * tracked_realloc(void *context, void *pointer, size_t bytes)
{
    allocation_state * state = context;
    state->calls++;
    if (state->calls == state->fail_at)
    {
        return NULL;
    }

    void *result = realloc(pointer, bytes);
    if (!pointer && result)
    {
        state->live++;
    }

    return result;
}

/* Release a tracked allocation. */
static void tracked_free(void *context, void *pointer)
{
    allocation_state * state = context;
    if (pointer)
    {
        state->live--;
    }

    free(pointer);
}

/* Failed initialization frees every partial allocation; rendering never allocates. */
static void test_lifecycle(void)
{
    allocation_state state = {0, 0, 0};
    asig_allocator allocator = {&state, tracked_alloc, tracked_realloc, tracked_free};
    asig_wg_verb mono;
    asig_st_reverb stereo;
    asig_st_rev view;
    for (int fail = 1; fail <= 2; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_wg_verb_init(&mono, 8000, 64, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_wg_verb_destroy(&mono);
        assert(state.live == 0);
    }

    for (int fail = 1; fail <= 3; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_st_reverb_init(&stereo, 8000, 64, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_st_reverb_destroy(&stereo);
        assert(state.live == 0);
    }

    state.fail_at = 0;
    assert(asig_wg_verb_init(&mono, 8000, 64, &allocator) == ASIG_OK);
    assert(asig_st_reverb_init(&stereo, 8000, 64, &allocator) == ASIG_OK);
    state.fail_at = state.calls + 1;
    assert(asig_st_rev_init(&view, 8000, 64, &stereo, 0, &allocator) == ASIG_OUT_OF_MEMORY);
    asig_st_rev_destroy(&view);
    state.fail_at = 0;
    assert(asig_st_rev_init(&view, 8000, 64, &stereo, 2, &allocator) == ASIG_INVALID_ARGUMENT);
    assert(asig_st_rev_init(&view, 8000, 64, &stereo, 0, &allocator) == ASIG_OK);
    const asig_stream *descriptor = view.source;
    asig_sample input_data[64] = {1};
    asig_stream input;
    memset(&input, 0, sizeof(input));
    input.data = input_data;
    input.bufsize = 64;
    assert(asig_wg_verb_set_input(&mono, 0, &input) == ASIG_OK);
    assert(asig_st_reverb_set_input(&stereo, 0, &input) == ASIG_OK);
    assert(asig_wg_verb_set_input(&mono, 0, NULL) == ASIG_INVALID_ARGUMENT);
    assert(mono.input_stream == &input);
    uint32_t shared = 9231;
    asig_wg_verb_set_random_state(&mono, &shared);
    asig_st_reverb_set_random_state(&stereo, &shared);
    int calls = state.calls;
    for (int block = 0; block < 180; block++)
    {
        asig_wg_verb_process(&mono);
        asig_st_reverb_process(&stereo);
        asig_st_rev_process(&view);
        compare(view.base.data, stereo.buffer_streams, 64);
    }

    assert(state.calls == calls && shared != 9231);
    asig_sample phase = mono.rnd_time[0];
    asig_wg_verb_reset(&mono);
    assert(mono.rnd_time[0] == phase && mono.total_signal == 0);
    for (int i = 0; i < 8; i++)
    {
        assert(mono.in_count[i] == 0 && mono.last_samples[i] == 0);
        for (int j = 0; j <= mono.size[i]; j++)
        {
            assert(mono.buffer[i][j] == 0);
        }
    }

    asig_sample *storage = stereo.storage;
    assert(asig_st_reverb_set_room_size(&stereo, NAN) == ASIG_INVALID_ARGUMENT);
    assert(stereo.storage == storage);
    for (int pass = 0; pass < 4; pass++)
    {
        assert(asig_st_reverb_set_room_size(&stereo, pass % 2 ? 4 : .25) == ASIG_OK);
        assert(view.source == descriptor && stereo.storage == storage);
        asig_st_reverb_process(&stereo);
        asig_st_rev_process(&view);
    }

    asig_st_reverb_reset(&stereo);
    assert(state.calls == calls);
    asig_st_rev_destroy(&view);
    asig_st_reverb_destroy(&stereo);
    asig_wg_verb_destroy(&mono);
    assert(state.live == 0);
    assert(asig_wg_verb_init(&mono, 1, 64, NULL) == ASIG_INVALID_ARGUMENT);
    asig_wg_verb_destroy(&mono);
    assert(asig_st_reverb_init(&stereo, 1, 64, NULL) == ASIG_INVALID_ARGUMENT);
    asig_st_reverb_destroy(&stereo);
}

/* Exercise short delay boundaries and fractional room lengths under sanitizers. */
static void test_short_delays(void)
{
    asig_st_reverb stereo;
    asig_wg_verb mono;
    asig_stream input;
    asig_sample data[64] = {1};
    memset(&input, 0, sizeof(input));
    input.data = data;
    input.bufsize = 64;
    assert(asig_wg_verb_init(&mono, 32, 64, NULL) == ASIG_OK);
    assert(asig_wg_verb_set_input(&mono, 0, &input) == ASIG_OK);
    for (int block = 0; block < 10; block++)
    {
        asig_wg_verb_process(&mono);
    }

    asig_wg_verb_destroy(&mono);
    assert(asig_st_reverb_init(&stereo, 320, 64, NULL) == ASIG_OK);
    assert(asig_st_reverb_set_input(&stereo, 0, &input) == ASIG_OK);
    for (int edit = 0; edit < 100; edit++)
    {
        assert(asig_st_reverb_set_room_size(&stereo, .25 + edit * .0375) == ASIG_OK);
        for (int block = 0; block < 3; block++)
        {
            asig_st_reverb_process(&stereo);
        }
    }

    asig_st_reverb_destroy(&stereo);
}

int main(void)
{

    test_lifecycle();
    test_short_delays();

    return 0;
}
