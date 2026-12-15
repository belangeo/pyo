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
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Compare independent loops, including persistent output slots between blocks. */
static void compare(const asig_sample *actual, const asig_sample *expected, int frames)
{
    for (int i = 0; i < frames; i++)
    {
        if (!((actual[i] == expected[i] || (isnan(actual[i]) && isnan(expected[i])) || fabs(actual[i] - expected[i]) <= 1e-6)))
        {
            fprintf(stderr, "sample %d: %.17g != %.17g\n", i, (double)actual[i], (double)expected[i]);
        }

        assert(
            (actual[i] == expected[i] || (isnan(actual[i]) && isnan(expected[i])) || fabs(actual[i] - expected[i]) <= 1e-6)
        );
    }
}

/* Check all scalar/audio dispatch combinations against the original loops. */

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

/* Failed filter preparation preserves every pointer, count and history sample. */
static void test_allocator(void)
{
    allocation_state state = {0, 0, 0};
    asig_allocator allocator = {&state, tracked_alloc, tracked_realloc, tracked_free};
    asig_resample self;
    assert(asig_resample_init(&self, 1000, 8, 2, 0, 5, &allocator) == ASIG_OK);
    asig_sample data[16] = {1, 0, .2, .7};
    asig_stream input;
    memset(&input, 0, sizeof(input));
    input.data = data;
    input.bufsize = 16;
    assert(asig_resample_set_input(&self, 0, &input) == ASIG_OK);
    int calls = state.calls;
    asig_resample_process(&self);
    assert(state.calls == calls);
    asig_sample before[20];
    memcpy(before, self.workspace, sizeof(before));
    asig_sample *workspace = self.workspace;
    int count = self.count;
    for (int fail = 1; fail <= 3; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_resample_set_mode(&self, 3) == ASIG_OUT_OF_MEMORY);
        assert(self.workspace == workspace && self.count == count && self.size == 10);
        assert(memcmp(before, workspace, sizeof(before)) == 0);
    }

    state.fail_at = 0;
    assert(asig_resample_set_mode(&self, 2) == ASIG_OK);
    assert(self.count >= 0 && self.count < 2);
    asig_resample_process(&self);
    asig_resample_destroy(&self);
    assert(state.live == 0);

    asig_snap snap;
    assert(asig_snap_init(&snap, 1000, 8, &allocator) == ASIG_OK);
    const asig_sample choices[] = {0, 4, 7};
    assert(asig_snap_set_choice(&snap, choices, 3) == ASIG_OK);
    asig_sample *pool = snap.choice;
    state.fail_at = state.calls + 1;
    assert(asig_snap_set_choice(&snap, choices, 3) == ASIG_OUT_OF_MEMORY);
    assert(snap.choice == pool && snap.choice_count == 3);
    assert(asig_snap_set_choice(&snap, NULL, 0) == ASIG_INVALID_ARGUMENT);
    state.fail_at = 0;
    assert(asig_snap_set_input(&snap, 0, &input) == ASIG_OK);
    calls = state.calls;
    asig_snap_process(&snap);
    assert(state.calls == calls);
    asig_snap_destroy(&snap);
    assert(state.live == 0);
}

/* Host-observed Print events, independent of Python stdout. */
typedef struct
{
    int count;
    asig_sample values[32];
} reports;

/* Record selected values synchronously. */
static void report(void *object, asig_sample value)
{
    reports * events = object;
    assert(events->count < 32);
    events->values[events->count++] = value;
}

/* Print emits silence and retains its interval clock between processing calls. */
static void test_print(void)
{
    asig_print self;
    asig_stream input;
    asig_sample data[] = {0, 0, 1, 1, 2, 2, 0, 0};
    memset(&input, 0, sizeof(input));
    input.data = data;
    input.bufsize = 8;
    reports events;
    memset(&events, 0, sizeof(events));
    assert(asig_print_init(&self, 1000, 8, NULL) == ASIG_OK);
    assert(asig_print_set_input(&self, 0, &input) == ASIG_OK);
    assert(asig_print_set_reporter(&self, report, &events) == ASIG_OK);
    assert(asig_print_set_method(&self, 1) == ASIG_OK);
    asig_print_process(&self);
    assert(events.count == 4);
    const asig_sample expected[] = {0, 1, 2, 0};
    compare(events.values, expected, 4);
    for (int i = 0; i < 8; i++)
    {
        assert(self.base.data[i] == 0);
    }

    assert(asig_print_set_interval(&self, NAN) == ASIG_INVALID_ARGUMENT);
    assert(asig_print_set_method(&self, 0) == ASIG_OK);
    assert(asig_print_set_interval(&self, 0) == ASIG_OK);
    asig_print_process(&self);
    assert(events.count == 12);
    assert(asig_print_set_reporter(&self, NULL, NULL) == ASIG_OK);
    asig_print_process(&self);
    assert(events.count == 12);
    asig_print_destroy(&self);
}

/* Every initializer has deterministic cleanup after allocator failure. */
static void test_initialization_failures(void)
{
    allocation_state state = {0, 0, 0};
    asig_allocator allocator = {&state, tracked_alloc, tracked_realloc, tracked_free};
    asig_print print;
    for (int fail = 1; fail <= 1; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_print_init(&print, 1000, 8, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_print_destroy(&print);
        assert(state.live == 0);
    }

    asig_snap snap;
    for (int fail = 1; fail <= 1; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_snap_init(&snap, 1000, 8, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_snap_destroy(&snap);
        assert(state.live == 0);
    }

    asig_interp interp;
    for (int fail = 1; fail <= 1; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_interp_init(&interp, 1000, 8, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_interp_destroy(&interp);
        assert(state.live == 0);
    }

    asig_samp_hold samp_hold;
    for (int fail = 1; fail <= 1; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_samp_hold_init(&samp_hold, 1000, 8, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_samp_hold_destroy(&samp_hold);
        assert(state.live == 0);
    }

    asig_track_hold track_hold;
    for (int fail = 1; fail <= 1; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_track_hold_init(&track_hold, 1000, 8, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_track_hold_destroy(&track_hold);
        assert(state.live == 0);
    }

    asig_compare compare;
    for (int fail = 1; fail <= 1; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_compare_init(&compare, 1000, 8, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_compare_destroy(&compare);
        assert(state.live == 0);
    }

    asig_between between;
    for (int fail = 1; fail <= 1; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_between_init(&between, 1000, 8, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_between_destroy(&between);
        assert(state.live == 0);
    }

    asig_denorm denorm;
    for (int fail = 1; fail <= 1; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_denorm_init(&denorm, 1000, 8, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_denorm_destroy(&denorm);
        assert(state.live == 0);
    }

    asig_db_to_a db_to_a;
    for (int fail = 1; fail <= 1; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_db_to_a_init(&db_to_a, 1000, 8, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_db_to_a_destroy(&db_to_a);
        assert(state.live == 0);
    }

    asig_a_to_db a_to_db;
    for (int fail = 1; fail <= 1; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_a_to_db_init(&a_to_db, 1000, 8, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_a_to_db_destroy(&a_to_db);
        assert(state.live == 0);
    }

    asig_scale scale;
    for (int fail = 1; fail <= 1; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_scale_init(&scale, 1000, 8, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_scale_destroy(&scale);
        assert(state.live == 0);
    }

    asig_cents_to_transpo cents_to_transpo;
    for (int fail = 1; fail <= 1; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_cents_to_transpo_init(&cents_to_transpo, 1000, 8, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_cents_to_transpo_destroy(&cents_to_transpo);
        assert(state.live == 0);
    }

    asig_transpo_to_cents transpo_to_cents;
    for (int fail = 1; fail <= 1; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_transpo_to_cents_init(&transpo_to_cents, 1000, 8, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_transpo_to_cents_destroy(&transpo_to_cents);
        assert(state.live == 0);
    }

    asig_m_to_f m_to_f;
    for (int fail = 1; fail <= 1; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_m_to_f_init(&m_to_f, 1000, 8, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_m_to_f_destroy(&m_to_f);
        assert(state.live == 0);
    }

    asig_f_to_m f_to_m;
    for (int fail = 1; fail <= 1; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_f_to_m_init(&f_to_m, 1000, 8, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_f_to_m_destroy(&f_to_m);
        assert(state.live == 0);
    }

    asig_m_to_t m_to_t;
    for (int fail = 1; fail <= 1; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_m_to_t_init(&m_to_t, 1000, 8, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_m_to_t_destroy(&m_to_t);
        assert(state.live == 0);
    }

    asig_resample resample;
    for (int fail = 1; fail <= 4; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_resample_init(&resample, 1000, 8, 2, 0, 4, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_resample_destroy(&resample);
        assert(state.live == 0);
    }

}

/* Server transitions must snapshot both sides of the conversion boundary. */
static void test_server_resampling(void)
{
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 8000, 8, 2) == ASIG_OK);
    const int factors[] = {-4, -2, 2, 4};
    for (int i = 0; i < 4; i++)
    {
        int factor = factors[i];
        asig_resample entering, returning;
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_resample_init_from_server(&entering, &server, 1, NULL) == ASIG_OK);
        assert(entering.factor == (factor < 0 ? -factor : factor));
        assert(entering.dir == (factor > 0));
        assert(entering.input_frames == 8);
        asig_server_end_resampling(&server);
        assert(asig_resample_init_from_server(&returning, &server, 1, NULL) == ASIG_OK);
        assert(returning.factor == entering.factor && returning.dir != entering.dir);
        assert(returning.input_frames == entering.base.bufsize);
        asig_resample_destroy(&returning);
        asig_resample_destroy(&entering);
    }

    asig_server_destroy(&server);
}

/* Bound conversion inputs that previously overflowed or stalled integer conversion. */
static void test_snap_extremes(void)
{
    asig_snap self;
    asig_stream input;
    asig_sample data[] = {NAN, INFINITY, -INFINITY, 1e30, -1e30, 1e9, -1e9, 0};
    memset(&input, 0, sizeof(input));
    input.data = data;
    input.bufsize = 8;
    assert(asig_snap_init(&self, 1000, 8, NULL) == ASIG_OK);
    const asig_sample choices[] = {-1e30, -1e29};
    assert(asig_snap_set_choice(&self, choices, 2) == ASIG_OK);
    assert(asig_snap_set_input(&self, 0, &input) == ASIG_OK);
    assert(asig_snap_set_scale(&self, 2) == ASIG_OK);
    asig_snap_process(&self);
    for (int i = 0; i < 8; i++)
    {
        assert(isfinite(self.base.data[i]));
    }

    asig_snap_destroy(&self);
}

int main(int argc, char **argv)
{
    /* Run one existing contract independently when selected by its processor unit. */
    if (argc == 2)
    {
        if (strcmp(argv[1], "print") == 0)
        {
            test_print();

            return 0;
        }

        return 1;
    }

    test_allocator();
    test_print();
    test_initialization_failures();
    test_server_resampling();
    test_snap_extremes();

    return 0;
}
