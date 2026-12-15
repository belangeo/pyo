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

#include <math.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* Fault injection and callback allocation accounting. */
typedef struct
{
    int remaining;
    int calls;
    int live;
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
    state->live += memory != NULL;

    return memory;
}

static void *resize(void *context, void *memory, size_t bytes)
{
    allocation_state *state = context;
    state->calls++;

    return realloc(memory, bytes);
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

static void near(asig_sample actual, asig_sample expected)
{
#ifdef ASIG_USE_DOUBLE
    assert(fabs(actual - expected) <= 1e-12 * (1 + fabs(expected)));
#else
    assert(fabs(actual - expected) <= 2e-6 * (1 + fabs(expected)));
#endif // ASIG_USE_DOUBLE
}

/* Compare arithmetic independently after each original generator has completed its block. */

static void set_arithmetic(asig_object *base, asig_stream *control, int mul_mode, int add_mode)
{
    if (mul_mode == 0)
    {
        asig_object_set_mul(base, .7);
    }
    else if (mul_mode == 1)
    {
        asig_object_set_mul_stream(base, control);
    }
    else
    {
        asig_object_set_div_stream(base, control);
    }

    if (add_mode == 0)
    {
        asig_object_set_add(base, .01);
    }
    else if (add_mode == 1)
    {
        asig_object_set_add_stream(base, control);
    }
    else
    {
        asig_object_set_sub_stream(base, control);
    }
}

/* Independent FastSine reference comparison across controls and edits. */

static void test_fast_sine_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_fast_sine self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_fast_sine_init(&self, 44100, 64, .23, 1, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_fast_sine_destroy(&self);
        asig_fast_sine_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_fast_sine_init(&self, 0, 64, .23, 1, NULL) == ASIG_INVALID_ARGUMENT);
    asig_fast_sine_destroy(&self);
    assert(asig_fast_sine_init(&self, 44100, 0, .23, 1, NULL) == ASIG_INVALID_ARGUMENT);
    asig_fast_sine_destroy(&self);
    assert(asig_fast_sine_init(&self, 44100, 64, .23, 1, NULL) == ASIG_OK);
    assert(asig_fast_sine_set_freq(&self, .3, &source) == ASIG_OK);
    assert(asig_fast_sine_set_freq(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.freq == .3 && self.freq_stream == &source);
    asig_fast_sine_destroy(&self);
}

/* Independent SineLoop reference comparison across controls and edits. */

static void test_sine_loop_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_sine_loop self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_sine_loop_init(&self, 44100, 64, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_sine_loop_destroy(&self);
        asig_sine_loop_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_sine_loop_init(&self, 0, 64, NULL) == ASIG_INVALID_ARGUMENT);
    asig_sine_loop_destroy(&self);
    assert(asig_sine_loop_init(&self, 44100, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_sine_loop_destroy(&self);
    assert(asig_sine_loop_init(&self, 44100, 64, NULL) == ASIG_OK);
    assert(asig_sine_loop_set_freq(&self, .3, &source) == ASIG_OK);
    assert(asig_sine_loop_set_freq(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.freq == .3 && self.freq_stream == &source);
    assert(asig_sine_loop_set_feedback(&self, .3, &source) == ASIG_OK);
    assert(asig_sine_loop_set_feedback(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.feedback == .3 && self.feedback_stream == &source);
    asig_sine_loop_destroy(&self);
}

/* Independent Osc reference comparison across controls and edits. */

static void test_osc_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_osc self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_osc_init(&self, 44100, 64, &table, 2, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_osc_destroy(&self);
        asig_osc_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_osc_init(&self, 0, 64, &table, 2, NULL) == ASIG_INVALID_ARGUMENT);
    asig_osc_destroy(&self);
    assert(asig_osc_init(&self, 44100, 0, &table, 2, NULL) == ASIG_INVALID_ARGUMENT);
    asig_osc_destroy(&self);
    assert(asig_osc_init(&self, 44100, 64, &table, 2, NULL) == ASIG_OK);
    assert(asig_osc_set_freq(&self, .3, &source) == ASIG_OK);
    assert(asig_osc_set_freq(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.freq == .3 && self.freq_stream == &source);
    assert(asig_osc_set_phase(&self, .3, &source) == ASIG_OK);
    assert(asig_osc_set_phase(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.phase == .3 && self.phase_stream == &source);
    assert(asig_osc_set_table(&self, NULL) == ASIG_INVALID_ARGUMENT);
    asig_osc_destroy(&self);
}

/* Independent OscLoop reference comparison across controls and edits. */

static void test_osc_loop_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_osc_loop self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_osc_loop_init(&self, 44100, 64, &table, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_osc_loop_destroy(&self);
        asig_osc_loop_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_osc_loop_init(&self, 0, 64, &table, NULL) == ASIG_INVALID_ARGUMENT);
    asig_osc_loop_destroy(&self);
    assert(asig_osc_loop_init(&self, 44100, 0, &table, NULL) == ASIG_INVALID_ARGUMENT);
    asig_osc_loop_destroy(&self);
    assert(asig_osc_loop_init(&self, 44100, 64, &table, NULL) == ASIG_OK);
    assert(asig_osc_loop_set_freq(&self, .3, &source) == ASIG_OK);
    assert(asig_osc_loop_set_freq(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.freq == .3 && self.freq_stream == &source);
    assert(asig_osc_loop_set_feedback(&self, .3, &source) == ASIG_OK);
    assert(asig_osc_loop_set_feedback(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.feedback == .3 && self.feedback_stream == &source);
    assert(asig_osc_loop_set_table(&self, NULL) == ASIG_INVALID_ARGUMENT);
    asig_osc_loop_destroy(&self);
}

/* Independent OscTrig reference comparison across controls and edits. */

static void test_osc_trig_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_osc_trig self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_osc_trig_init(&self, 44100, 64, &table, &source, 2, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_osc_trig_destroy(&self);
        asig_osc_trig_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_osc_trig_init(&self, 0, 64, &table, &source, 2, NULL) == ASIG_INVALID_ARGUMENT);
    asig_osc_trig_destroy(&self);
    assert(asig_osc_trig_init(&self, 44100, 0, &table, &source, 2, NULL) == ASIG_INVALID_ARGUMENT);
    asig_osc_trig_destroy(&self);
    assert(asig_osc_trig_init(&self, 44100, 64, &table, &source, 2, NULL) == ASIG_OK);
    assert(asig_osc_trig_set_freq(&self, .3, &source) == ASIG_OK);
    assert(asig_osc_trig_set_freq(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.freq == .3 && self.freq_stream == &source);
    assert(asig_osc_trig_set_phase(&self, .3, &source) == ASIG_OK);
    assert(asig_osc_trig_set_phase(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.phase == .3 && self.phase_stream == &source);
    assert(asig_osc_trig_set_trig(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.trig_stream == &source);
    assert(asig_osc_trig_set_table(&self, NULL) == ASIG_INVALID_ARGUMENT);
    asig_osc_trig_destroy(&self);
}

/* Independent Phasor reference comparison across controls and edits. */

static void test_phasor_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_phasor self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_phasor_init(&self, 44100, 64, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_phasor_destroy(&self);
        asig_phasor_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_phasor_init(&self, 0, 64, NULL) == ASIG_INVALID_ARGUMENT);
    asig_phasor_destroy(&self);
    assert(asig_phasor_init(&self, 44100, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_phasor_destroy(&self);
    assert(asig_phasor_init(&self, 44100, 64, NULL) == ASIG_OK);
    assert(asig_phasor_set_freq(&self, .3, &source) == ASIG_OK);
    assert(asig_phasor_set_freq(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.freq == .3 && self.freq_stream == &source);
    assert(asig_phasor_set_phase(&self, .3, &source) == ASIG_OK);
    assert(asig_phasor_set_phase(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.phase == .3 && self.phase_stream == &source);
    asig_phasor_destroy(&self);
}

/* Independent Pointer reference comparison across controls and edits. */

static void test_pointer_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_pointer self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_pointer_init(&self, 44100, 64, &table, &source, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_pointer_destroy(&self);
        asig_pointer_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_pointer_init(&self, 0, 64, &table, &source, NULL) == ASIG_INVALID_ARGUMENT);
    asig_pointer_destroy(&self);
    assert(asig_pointer_init(&self, 44100, 0, &table, &source, NULL) == ASIG_INVALID_ARGUMENT);
    asig_pointer_destroy(&self);
    assert(asig_pointer_init(&self, 44100, 64, &table, &source, NULL) == ASIG_OK);
    assert(asig_pointer_set_index(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.index_stream == &source);
    assert(asig_pointer_set_table(&self, NULL) == ASIG_INVALID_ARGUMENT);
    asig_pointer_destroy(&self);
}

/* Independent Pointer2 reference comparison across controls and edits. */

static void test_pointer2_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_pointer2 self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_pointer2_init(&self, 44100, 64, &table, &source, 2, 1, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_pointer2_destroy(&self);
        asig_pointer2_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_pointer2_init(&self, 0, 64, &table, &source, 2, 1, NULL) == ASIG_INVALID_ARGUMENT);
    asig_pointer2_destroy(&self);
    assert(asig_pointer2_init(&self, 44100, 0, &table, &source, 2, 1, NULL) == ASIG_INVALID_ARGUMENT);
    asig_pointer2_destroy(&self);
    assert(asig_pointer2_init(&self, 44100, 64, &table, &source, 2, 1, NULL) == ASIG_OK);
    assert(asig_pointer2_set_index(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.index_stream == &source);
    assert(asig_pointer2_set_table(&self, NULL) == ASIG_INVALID_ARGUMENT);
    asig_pointer2_destroy(&self);
}

/* Independent TableIndex reference comparison across controls and edits. */

static void test_table_index_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_table_index self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_table_index_init(&self, 44100, 64, &table, &source, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_table_index_destroy(&self);
        asig_table_index_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_table_index_init(&self, 0, 64, &table, &source, NULL) == ASIG_INVALID_ARGUMENT);
    asig_table_index_destroy(&self);
    assert(asig_table_index_init(&self, 44100, 0, &table, &source, NULL) == ASIG_INVALID_ARGUMENT);
    asig_table_index_destroy(&self);
    assert(asig_table_index_init(&self, 44100, 64, &table, &source, NULL) == ASIG_OK);
    assert(asig_table_index_set_index(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.index_stream == &source);
    assert(asig_table_index_set_table(&self, NULL) == ASIG_INVALID_ARGUMENT);
    asig_table_index_destroy(&self);
}

/* Independent Lookup reference comparison across controls and edits. */

static void test_lookup_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_lookup self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_lookup_init(&self, 44100, 64, &table, &source, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_lookup_destroy(&self);
        asig_lookup_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_lookup_init(&self, 0, 64, &table, &source, NULL) == ASIG_INVALID_ARGUMENT);
    asig_lookup_destroy(&self);
    assert(asig_lookup_init(&self, 44100, 0, &table, &source, NULL) == ASIG_INVALID_ARGUMENT);
    asig_lookup_destroy(&self);
    assert(asig_lookup_init(&self, 44100, 64, &table, &source, NULL) == ASIG_OK);
    assert(asig_lookup_set_index(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.index_stream == &source);
    assert(asig_lookup_set_table(&self, NULL) == ASIG_INVALID_ARGUMENT);
    asig_lookup_destroy(&self);
}

/* Independent Pulsar reference comparison across controls and edits. */

static void test_pulsar_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_pulsar self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_pulsar_init(&self, 44100, 64, &table, &table, 2, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_pulsar_destroy(&self);
        asig_pulsar_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_pulsar_init(&self, 0, 64, &table, &table, 2, NULL) == ASIG_INVALID_ARGUMENT);
    asig_pulsar_destroy(&self);
    assert(asig_pulsar_init(&self, 44100, 0, &table, &table, 2, NULL) == ASIG_INVALID_ARGUMENT);
    asig_pulsar_destroy(&self);
    assert(asig_pulsar_init(&self, 44100, 64, &table, &table, 2, NULL) == ASIG_OK);
    assert(asig_pulsar_set_freq(&self, .3, &source) == ASIG_OK);
    assert(asig_pulsar_set_freq(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.freq == .3 && self.freq_stream == &source);
    assert(asig_pulsar_set_phase(&self, .3, &source) == ASIG_OK);
    assert(asig_pulsar_set_phase(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.phase == .3 && self.phase_stream == &source);
    assert(asig_pulsar_set_frac(&self, .3, &source) == ASIG_OK);
    assert(asig_pulsar_set_frac(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.frac == .3 && self.frac_stream == &source);
    assert(asig_pulsar_set_table(&self, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_pulsar_set_env(&self, NULL) == ASIG_INVALID_ARGUMENT);
    asig_pulsar_destroy(&self);
}

/* Independent Fm reference comparison across controls and edits. */

static void test_fm_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_fm self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_fm_init(&self, 44100, 64, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_fm_destroy(&self);
        asig_fm_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_fm_init(&self, 0, 64, NULL) == ASIG_INVALID_ARGUMENT);
    asig_fm_destroy(&self);
    assert(asig_fm_init(&self, 44100, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_fm_destroy(&self);
    assert(asig_fm_init(&self, 44100, 64, NULL) == ASIG_OK);
    assert(asig_fm_set_car(&self, .3, &source) == ASIG_OK);
    assert(asig_fm_set_car(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.car == .3 && self.car_stream == &source);
    assert(asig_fm_set_ratio(&self, .3, &source) == ASIG_OK);
    assert(asig_fm_set_ratio(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.ratio == .3 && self.ratio_stream == &source);
    assert(asig_fm_set_index(&self, .3, &source) == ASIG_OK);
    assert(asig_fm_set_index(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.index == .3 && self.index_stream == &source);
    asig_fm_destroy(&self);
}

/* Independent CrossFm reference comparison across controls and edits. */

static void test_cross_fm_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_cross_fm self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_cross_fm_init(&self, 44100, 64, &allocator);
        assert(status == (fail < 2 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_cross_fm_destroy(&self);
        asig_cross_fm_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_cross_fm_init(&self, 0, 64, NULL) == ASIG_INVALID_ARGUMENT);
    asig_cross_fm_destroy(&self);
    assert(asig_cross_fm_init(&self, 44100, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_cross_fm_destroy(&self);
    assert(asig_cross_fm_init(&self, 44100, 64, NULL) == ASIG_OK);
    assert(asig_cross_fm_set_car(&self, .3, &source) == ASIG_OK);
    assert(asig_cross_fm_set_car(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.car == .3 && self.car_stream == &source);
    assert(asig_cross_fm_set_ratio(&self, .3, &source) == ASIG_OK);
    assert(asig_cross_fm_set_ratio(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.ratio == .3 && self.ratio_stream == &source);
    assert(asig_cross_fm_set_ind1(&self, .3, &source) == ASIG_OK);
    assert(asig_cross_fm_set_ind1(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.ind1 == .3 && self.ind1_stream == &source);
    assert(asig_cross_fm_set_ind2(&self, .3, &source) == ASIG_OK);
    assert(asig_cross_fm_set_ind2(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.ind2 == .3 && self.ind2_stream == &source);
    asig_cross_fm_destroy(&self);
}

/* Independent Blit reference comparison across controls and edits. */

static void test_blit_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_blit self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_blit_init(&self, 44100, 64, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_blit_destroy(&self);
        asig_blit_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_blit_init(&self, 0, 64, NULL) == ASIG_INVALID_ARGUMENT);
    asig_blit_destroy(&self);
    assert(asig_blit_init(&self, 44100, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_blit_destroy(&self);
    assert(asig_blit_init(&self, 44100, 64, NULL) == ASIG_OK);
    assert(asig_blit_set_freq(&self, .3, &source) == ASIG_OK);
    assert(asig_blit_set_freq(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.freq == .3 && self.freq_stream == &source);
    assert(asig_blit_set_harms(&self, .3, &source) == ASIG_OK);
    assert(asig_blit_set_harms(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.harms == .3 && self.harms_stream == &source);
    asig_blit_destroy(&self);
}

/* Independent Rossler reference comparison across controls and edits. */

static void test_rossler_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_rossler self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_rossler_init(&self, 44100, 64, &allocator);
        assert(status == (fail < 2 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_rossler_destroy(&self);
        asig_rossler_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_rossler_init(&self, 0, 64, NULL) == ASIG_INVALID_ARGUMENT);
    asig_rossler_destroy(&self);
    assert(asig_rossler_init(&self, 44100, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_rossler_destroy(&self);
    assert(asig_rossler_init(&self, 44100, 64, NULL) == ASIG_OK);
    assert(asig_rossler_set_pitch(&self, .3, &source) == ASIG_OK);
    assert(asig_rossler_set_pitch(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.pitch == .3 && self.pitch_stream == &source);
    assert(asig_rossler_set_chaos(&self, .3, &source) == ASIG_OK);
    assert(asig_rossler_set_chaos(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.chaos == .3 && self.chaos_stream == &source);
    asig_rossler_destroy(&self);
}

/* Independent RosslerAlt reference comparison across controls and edits. */

static void test_rossler_alt_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_rossler producer;
    assert(asig_rossler_init(&producer, 44100, 64, NULL) == ASIG_OK);
    asig_rossler_alt self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_rossler_alt_init(&self, 44100, 64, &producer, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_rossler_alt_destroy(&self);
        asig_rossler_alt_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_rossler_alt_init(&self, 0, 64, &producer, NULL) == ASIG_INVALID_ARGUMENT);
    asig_rossler_alt_destroy(&self);
    assert(asig_rossler_alt_init(&self, 44100, 0, &producer, NULL) == ASIG_INVALID_ARGUMENT);
    asig_rossler_alt_destroy(&self);
    assert(asig_rossler_alt_init(&self, 44100, 64, &producer, NULL) == ASIG_OK);
    asig_rossler_alt_destroy(&self);
    asig_rossler_destroy(&producer);
}

/* Independent Lorenz reference comparison across controls and edits. */

static void test_lorenz_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_lorenz self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_lorenz_init(&self, 44100, 64, &allocator);
        assert(status == (fail < 2 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_lorenz_destroy(&self);
        asig_lorenz_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_lorenz_init(&self, 0, 64, NULL) == ASIG_INVALID_ARGUMENT);
    asig_lorenz_destroy(&self);
    assert(asig_lorenz_init(&self, 44100, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_lorenz_destroy(&self);
    assert(asig_lorenz_init(&self, 44100, 64, NULL) == ASIG_OK);
    assert(asig_lorenz_set_pitch(&self, .3, &source) == ASIG_OK);
    assert(asig_lorenz_set_pitch(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.pitch == .3 && self.pitch_stream == &source);
    assert(asig_lorenz_set_chaos(&self, .3, &source) == ASIG_OK);
    assert(asig_lorenz_set_chaos(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.chaos == .3 && self.chaos_stream == &source);
    asig_lorenz_destroy(&self);
}

/* Independent LorenzAlt reference comparison across controls and edits. */

static void test_lorenz_alt_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_lorenz producer;
    assert(asig_lorenz_init(&producer, 44100, 64, NULL) == ASIG_OK);
    asig_lorenz_alt self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_lorenz_alt_init(&self, 44100, 64, &producer, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_lorenz_alt_destroy(&self);
        asig_lorenz_alt_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_lorenz_alt_init(&self, 0, 64, &producer, NULL) == ASIG_INVALID_ARGUMENT);
    asig_lorenz_alt_destroy(&self);
    assert(asig_lorenz_alt_init(&self, 44100, 0, &producer, NULL) == ASIG_INVALID_ARGUMENT);
    asig_lorenz_alt_destroy(&self);
    assert(asig_lorenz_alt_init(&self, 44100, 64, &producer, NULL) == ASIG_OK);
    asig_lorenz_alt_destroy(&self);
    asig_lorenz_destroy(&producer);
}

/* Independent ChenLee reference comparison across controls and edits. */

static void test_chen_lee_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_chen_lee self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_chen_lee_init(&self, 44100, 64, &allocator);
        assert(status == (fail < 2 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_chen_lee_destroy(&self);
        asig_chen_lee_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_chen_lee_init(&self, 0, 64, NULL) == ASIG_INVALID_ARGUMENT);
    asig_chen_lee_destroy(&self);
    assert(asig_chen_lee_init(&self, 44100, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_chen_lee_destroy(&self);
    assert(asig_chen_lee_init(&self, 44100, 64, NULL) == ASIG_OK);
    assert(asig_chen_lee_set_pitch(&self, .3, &source) == ASIG_OK);
    assert(asig_chen_lee_set_pitch(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.pitch == .3 && self.pitch_stream == &source);
    assert(asig_chen_lee_set_chaos(&self, .3, &source) == ASIG_OK);
    assert(asig_chen_lee_set_chaos(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.chaos == .3 && self.chaos_stream == &source);
    asig_chen_lee_destroy(&self);
}

/* Independent ChenLeeAlt reference comparison across controls and edits. */

static void test_chen_lee_alt_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_chen_lee producer;
    assert(asig_chen_lee_init(&producer, 44100, 64, NULL) == ASIG_OK);
    asig_chen_lee_alt self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_chen_lee_alt_init(&self, 44100, 64, &producer, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_chen_lee_alt_destroy(&self);
        asig_chen_lee_alt_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_chen_lee_alt_init(&self, 0, 64, &producer, NULL) == ASIG_INVALID_ARGUMENT);
    asig_chen_lee_alt_destroy(&self);
    assert(asig_chen_lee_alt_init(&self, 44100, 0, &producer, NULL) == ASIG_INVALID_ARGUMENT);
    asig_chen_lee_alt_destroy(&self);
    assert(asig_chen_lee_alt_init(&self, 44100, 64, &producer, NULL) == ASIG_OK);
    asig_chen_lee_alt_destroy(&self);
    asig_chen_lee_destroy(&producer);
}

/* Independent SumOsc reference comparison across controls and edits. */

static void test_sum_osc_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_sum_osc self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_sum_osc_init(&self, 44100, 64, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_sum_osc_destroy(&self);
        asig_sum_osc_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_sum_osc_init(&self, 0, 64, NULL) == ASIG_INVALID_ARGUMENT);
    asig_sum_osc_destroy(&self);
    assert(asig_sum_osc_init(&self, 44100, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_sum_osc_destroy(&self);
    assert(asig_sum_osc_init(&self, 44100, 64, NULL) == ASIG_OK);
    assert(asig_sum_osc_set_freq(&self, .3, &source) == ASIG_OK);
    assert(asig_sum_osc_set_freq(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.freq == .3 && self.freq_stream == &source);
    assert(asig_sum_osc_set_ratio(&self, .3, &source) == ASIG_OK);
    assert(asig_sum_osc_set_ratio(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.ratio == .3 && self.ratio_stream == &source);
    assert(asig_sum_osc_set_index(&self, .3, &source) == ASIG_OK);
    assert(asig_sum_osc_set_index(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.index == .3 && self.index_stream == &source);
    asig_sum_osc_destroy(&self);
}

/* Independent SuperSaw reference comparison across controls and edits. */

static void test_super_saw_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_super_saw self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_super_saw_init(&self, 44100, 64, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_super_saw_destroy(&self);
        asig_super_saw_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_super_saw_init(&self, 0, 64, NULL) == ASIG_INVALID_ARGUMENT);
    asig_super_saw_destroy(&self);
    assert(asig_super_saw_init(&self, 44100, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_super_saw_destroy(&self);
    assert(asig_super_saw_init(&self, 44100, 64, NULL) == ASIG_OK);
    assert(asig_super_saw_set_freq(&self, .3, &source) == ASIG_OK);
    assert(asig_super_saw_set_freq(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.freq == .3 && self.freq_stream == &source);
    assert(asig_super_saw_set_detune(&self, .3, &source) == ASIG_OK);
    assert(asig_super_saw_set_detune(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.detune == .3 && self.detune_stream == &source);
    assert(asig_super_saw_set_bal(&self, .3, &source) == ASIG_OK);
    assert(asig_super_saw_set_bal(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.bal == .3 && self.bal_stream == &source);
    asig_super_saw_destroy(&self);
}

/* Independent RCOsc reference comparison across controls and edits. */

static void test_rc_osc_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_rc_osc self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_rc_osc_init(&self, 44100, 64, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_rc_osc_destroy(&self);
        asig_rc_osc_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_rc_osc_init(&self, 0, 64, NULL) == ASIG_INVALID_ARGUMENT);
    asig_rc_osc_destroy(&self);
    assert(asig_rc_osc_init(&self, 44100, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_rc_osc_destroy(&self);
    assert(asig_rc_osc_init(&self, 44100, 64, NULL) == ASIG_OK);
    assert(asig_rc_osc_set_freq(&self, .3, &source) == ASIG_OK);
    assert(asig_rc_osc_set_freq(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.freq == .3 && self.freq_stream == &source);
    assert(asig_rc_osc_set_sharp(&self, .3, &source) == ASIG_OK);
    assert(asig_rc_osc_set_sharp(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.sharp == .3 && self.sharp_stream == &source);
    asig_rc_osc_destroy(&self);
}

/* Independent TableScale reference comparison across controls and edits. */

static void test_table_scale_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_table_scale self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_table_scale_init(&self, 44100, 64, &table, &outtable, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_table_scale_destroy(&self);
        asig_table_scale_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_table_scale_init(&self, 0, 64, &table, &outtable, NULL) == ASIG_INVALID_ARGUMENT);
    asig_table_scale_destroy(&self);
    assert(asig_table_scale_init(&self, 44100, 0, &table, &outtable, NULL) == ASIG_INVALID_ARGUMENT);
    asig_table_scale_destroy(&self);
    assert(asig_table_scale_init(&self, 44100, 64, &table, &outtable, NULL) == ASIG_OK);
    assert(asig_table_scale_set_table(&self, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_table_scale_set_outtable(&self, NULL) == ASIG_INVALID_ARGUMENT);
    asig_table_scale_destroy(&self);
}

/* Independent TableFill reference comparison across controls and edits. */

static void test_table_fill_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_table_fill self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_table_fill_init(&self, 44100, 64, &table, &source, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_table_fill_destroy(&self);
        asig_table_fill_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_table_fill_init(&self, 0, 64, &table, &source, NULL) == ASIG_INVALID_ARGUMENT);
    asig_table_fill_destroy(&self);
    assert(asig_table_fill_init(&self, 44100, 0, &table, &source, NULL) == ASIG_INVALID_ARGUMENT);
    asig_table_fill_destroy(&self);
    assert(asig_table_fill_init(&self, 44100, 64, &table, &source, NULL) == ASIG_OK);
    assert(asig_table_fill_set_input(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.input_stream == &source);
    assert(asig_table_fill_set_table(&self, NULL) == ASIG_INVALID_ARGUMENT);
    asig_table_fill_destroy(&self);
}

/* Independent TableScan reference comparison across controls and edits. */

static void test_table_scan_failures(void)
{
    asig_sample samples[129] = {0};
    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_stream source, short_source;
    asig_stream_init(&source, 64, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_table_scan self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_table_scan_init(&self, 44100, 64, &table, &allocator);
        assert(status == (fail < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_table_scan_destroy(&self);
        asig_table_scan_destroy(&self);
        assert(state.live == 0);
    }

    assert(asig_table_scan_init(&self, 0, 64, &table, NULL) == ASIG_INVALID_ARGUMENT);
    asig_table_scan_destroy(&self);
    assert(asig_table_scan_init(&self, 44100, 0, &table, NULL) == ASIG_INVALID_ARGUMENT);
    asig_table_scan_destroy(&self);
    assert(asig_table_scan_init(&self, 44100, 64, &table, NULL) == ASIG_OK);
    assert(asig_table_scan_set_table(&self, NULL) == ASIG_INVALID_ARGUMENT);
    asig_table_scan_destroy(&self);
}

/* FastSine configuration snapshots and native scheduler integration. */
static void test_fast_sine_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_fast_sine self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_fast_sine_init_from_server(&self, &server, .23, 1, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_fast_sine_process(&self);
        asig_fast_sine_destroy(&self);
    }

    assert(asig_fast_sine_init_from_server(&self, &server, .23, 1, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_fast_sine_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

/* SineLoop configuration snapshots and native scheduler integration. */
static void test_sine_loop_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_sine_loop self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_sine_loop_init_from_server(&self, &server, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_sine_loop_process(&self);
        asig_sine_loop_destroy(&self);
    }

    assert(asig_sine_loop_init_from_server(&self, &server, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_sine_loop_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

/* Osc configuration snapshots and native scheduler integration. */
static void test_osc_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_osc self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_osc_init_from_server(&self, &server, &table, 2, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_osc_process(&self);
        asig_osc_destroy(&self);
    }

    assert(asig_osc_init_from_server(&self, &server, &table, 2, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_osc_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_osc_limits(void)
{
    asig_sample *samples = malloc(3 * sizeof(asig_sample));
    assert(samples);
    samples[0] = .3;
    samples[1] = .2;
    samples[2] = .1;
    asig_table table, outtable;
    asig_table_init(&table, samples, 2, 48000);
    asig_table_init(&outtable, samples, 2, 48000);
    asig_sample controls[64];
    asig_stream source;
    asig_stream_init(&source, 64, controls, NULL, NULL);
    asig_osc self;
    assert(asig_osc_init(&self, 48000, 64, &table, 2, NULL) == ASIG_OK);
    const double extremes[] = {-1e30, 1e30, NAN, INFINITY, -INFINITY, -1, 0, 1};
    for (size_t j = 0; j < sizeof(extremes) / sizeof(extremes[0]); j++)
    {
        for (int i = 0; i < 64; i++)
        {
            controls[i] = extremes[j];
        }

        assert(asig_osc_set_freq(&self, extremes[j], j % 2 ? &source : NULL) == ASIG_OK);
        assert(asig_osc_set_phase(&self, extremes[j], j % 2 ? &source : NULL) == ASIG_OK);
        asig_osc_process(&self);
    }

    table.size = 1;
    outtable.size = 1;
    asig_osc_process(&self);
    table.data = NULL;
    asig_osc_process(&self);
    asig_osc_destroy(&self);
    free(samples);
}

/* OscLoop configuration snapshots and native scheduler integration. */
static void test_osc_loop_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_osc_loop self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_osc_loop_init_from_server(&self, &server, &table, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_osc_loop_process(&self);
        asig_osc_loop_destroy(&self);
    }

    assert(asig_osc_loop_init_from_server(&self, &server, &table, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_osc_loop_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_osc_loop_limits(void)
{
    asig_sample *samples = malloc(3 * sizeof(asig_sample));
    assert(samples);
    samples[0] = .3;
    samples[1] = .2;
    samples[2] = .1;
    asig_table table, outtable;
    asig_table_init(&table, samples, 2, 48000);
    asig_table_init(&outtable, samples, 2, 48000);
    asig_sample controls[64];
    asig_stream source;
    asig_stream_init(&source, 64, controls, NULL, NULL);
    asig_osc_loop self;
    assert(asig_osc_loop_init(&self, 48000, 64, &table, NULL) == ASIG_OK);
    const double extremes[] = {-1e30, 1e30, NAN, INFINITY, -INFINITY, -1, 0, 1};
    for (size_t j = 0; j < sizeof(extremes) / sizeof(extremes[0]); j++)
    {
        for (int i = 0; i < 64; i++)
        {
            controls[i] = extremes[j];
        }

        assert(asig_osc_loop_set_freq(&self, extremes[j], j % 2 ? &source : NULL) == ASIG_OK);
        assert(asig_osc_loop_set_feedback(&self, extremes[j], j % 2 ? &source : NULL) == ASIG_OK);
        asig_osc_loop_process(&self);
    }

    table.size = 1;
    outtable.size = 1;
    asig_osc_loop_process(&self);
    table.data = NULL;
    asig_osc_loop_process(&self);
    asig_osc_loop_destroy(&self);
    free(samples);
}

/* OscTrig configuration snapshots and native scheduler integration. */
static void test_osc_trig_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_osc_trig self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_osc_trig_init_from_server(&self, &server, &table, &source, 2, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_osc_trig_process(&self);
        asig_osc_trig_destroy(&self);
    }

    assert(asig_osc_trig_init_from_server(&self, &server, &table, &source, 2, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_osc_trig_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_osc_trig_limits(void)
{
    asig_sample *samples = malloc(3 * sizeof(asig_sample));
    assert(samples);
    samples[0] = .3;
    samples[1] = .2;
    samples[2] = .1;
    asig_table table, outtable;
    asig_table_init(&table, samples, 2, 48000);
    asig_table_init(&outtable, samples, 2, 48000);
    asig_sample controls[64];
    asig_stream source;
    asig_stream_init(&source, 64, controls, NULL, NULL);
    asig_osc_trig self;
    assert(asig_osc_trig_init(&self, 48000, 64, &table, &source, 2, NULL) == ASIG_OK);
    const double extremes[] = {-1e30, 1e30, NAN, INFINITY, -INFINITY, -1, 0, 1};
    for (size_t j = 0; j < sizeof(extremes) / sizeof(extremes[0]); j++)
    {
        for (int i = 0; i < 64; i++)
        {
            controls[i] = extremes[j];
        }

        assert(asig_osc_trig_set_freq(&self, extremes[j], j % 2 ? &source : NULL) == ASIG_OK);
        assert(asig_osc_trig_set_phase(&self, extremes[j], j % 2 ? &source : NULL) == ASIG_OK);
        asig_osc_trig_process(&self);
    }

    table.size = 1;
    outtable.size = 1;
    asig_osc_trig_process(&self);
    table.data = NULL;
    asig_osc_trig_process(&self);
    asig_osc_trig_destroy(&self);
    free(samples);
}

/* Phasor configuration snapshots and native scheduler integration. */
static void test_phasor_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_phasor self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_phasor_init_from_server(&self, &server, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_phasor_process(&self);
        asig_phasor_destroy(&self);
    }

    assert(asig_phasor_init_from_server(&self, &server, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_phasor_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

/* Pointer configuration snapshots and native scheduler integration. */
static void test_pointer_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_pointer self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_pointer_init_from_server(&self, &server, &table, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_pointer_process(&self);
        asig_pointer_destroy(&self);
    }

    assert(asig_pointer_init_from_server(&self, &server, &table, &source, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_pointer_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_pointer_limits(void)
{
    asig_sample *samples = malloc(3 * sizeof(asig_sample));
    assert(samples);
    samples[0] = .3;
    samples[1] = .2;
    samples[2] = .1;
    asig_table table, outtable;
    asig_table_init(&table, samples, 2, 48000);
    asig_table_init(&outtable, samples, 2, 48000);
    asig_sample controls[64];
    asig_stream source;
    asig_stream_init(&source, 64, controls, NULL, NULL);
    asig_pointer self;
    assert(asig_pointer_init(&self, 48000, 64, &table, &source, NULL) == ASIG_OK);
    const double extremes[] = {-1e30, 1e30, NAN, INFINITY, -INFINITY, -1, 0, 1};
    for (size_t j = 0; j < sizeof(extremes) / sizeof(extremes[0]); j++)
    {
        for (int i = 0; i < 64; i++)
        {
            controls[i] = extremes[j];
        }

        asig_pointer_process(&self);
    }

    table.size = 1;
    outtable.size = 1;
    asig_pointer_process(&self);
    table.data = NULL;
    asig_pointer_process(&self);
    asig_pointer_destroy(&self);
    free(samples);
}

/* Pointer2 configuration snapshots and native scheduler integration. */
static void test_pointer2_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_pointer2 self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_pointer2_init_from_server(&self, &server, &table, &source, 2, 1, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_pointer2_process(&self);
        asig_pointer2_destroy(&self);
    }

    assert(asig_pointer2_init_from_server(&self, &server, &table, &source, 2, 1, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_pointer2_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_pointer2_limits(void)
{
    asig_sample *samples = malloc(3 * sizeof(asig_sample));
    assert(samples);
    samples[0] = .3;
    samples[1] = .2;
    samples[2] = .1;
    asig_table table, outtable;
    asig_table_init(&table, samples, 2, 48000);
    asig_table_init(&outtable, samples, 2, 48000);
    asig_sample controls[64];
    asig_stream source;
    asig_stream_init(&source, 64, controls, NULL, NULL);
    asig_pointer2 self;
    assert(asig_pointer2_init(&self, 48000, 64, &table, &source, 2, 1, NULL) == ASIG_OK);
    const double extremes[] = {-1e30, 1e30, NAN, INFINITY, -INFINITY, -1, 0, 1};
    for (size_t j = 0; j < sizeof(extremes) / sizeof(extremes[0]); j++)
    {
        for (int i = 0; i < 64; i++)
        {
            controls[i] = extremes[j];
        }

        asig_pointer2_process(&self);
    }

    table.size = 1;
    outtable.size = 1;
    asig_pointer2_process(&self);
    table.data = NULL;
    asig_pointer2_process(&self);
    asig_pointer2_destroy(&self);
    free(samples);
}

/* TableIndex configuration snapshots and native scheduler integration. */
static void test_table_index_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_table_index self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_table_index_init_from_server(&self, &server, &table, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_table_index_process(&self);
        asig_table_index_destroy(&self);
    }

    assert(asig_table_index_init_from_server(&self, &server, &table, &source, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_table_index_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_table_index_limits(void)
{
    asig_sample *samples = malloc(3 * sizeof(asig_sample));
    assert(samples);
    samples[0] = .3;
    samples[1] = .2;
    samples[2] = .1;
    asig_table table, outtable;
    asig_table_init(&table, samples, 2, 48000);
    asig_table_init(&outtable, samples, 2, 48000);
    asig_sample controls[64];
    asig_stream source;
    asig_stream_init(&source, 64, controls, NULL, NULL);
    asig_table_index self;
    assert(asig_table_index_init(&self, 48000, 64, &table, &source, NULL) == ASIG_OK);
    const double extremes[] = {-1e30, 1e30, NAN, INFINITY, -INFINITY, -1, 0, 1};
    for (size_t j = 0; j < sizeof(extremes) / sizeof(extremes[0]); j++)
    {
        for (int i = 0; i < 64; i++)
        {
            controls[i] = extremes[j];
        }

        asig_table_index_process(&self);
    }

    table.size = 1;
    outtable.size = 1;
    asig_table_index_process(&self);
    table.data = NULL;
    asig_table_index_process(&self);
    asig_table_index_destroy(&self);
    free(samples);
}

/* Lookup configuration snapshots and native scheduler integration. */
static void test_lookup_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_lookup self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_lookup_init_from_server(&self, &server, &table, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_lookup_process(&self);
        asig_lookup_destroy(&self);
    }

    assert(asig_lookup_init_from_server(&self, &server, &table, &source, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_lookup_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_lookup_limits(void)
{
    asig_sample *samples = malloc(3 * sizeof(asig_sample));
    assert(samples);
    samples[0] = .3;
    samples[1] = .2;
    samples[2] = .1;
    asig_table table, outtable;
    asig_table_init(&table, samples, 2, 48000);
    asig_table_init(&outtable, samples, 2, 48000);
    asig_sample controls[64];
    asig_stream source;
    asig_stream_init(&source, 64, controls, NULL, NULL);
    asig_lookup self;
    assert(asig_lookup_init(&self, 48000, 64, &table, &source, NULL) == ASIG_OK);
    const double extremes[] = {-1e30, 1e30, NAN, INFINITY, -INFINITY, -1, 0, 1};
    for (size_t j = 0; j < sizeof(extremes) / sizeof(extremes[0]); j++)
    {
        for (int i = 0; i < 64; i++)
        {
            controls[i] = extremes[j];
        }

        asig_lookup_process(&self);
    }

    table.size = 1;
    outtable.size = 1;
    asig_lookup_process(&self);
    table.data = NULL;
    asig_lookup_process(&self);
    asig_lookup_destroy(&self);
    free(samples);
}

/* Pulsar configuration snapshots and native scheduler integration. */
static void test_pulsar_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_pulsar self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_pulsar_init_from_server(&self, &server, &table, &table, 2, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_pulsar_process(&self);
        asig_pulsar_destroy(&self);
    }

    assert(asig_pulsar_init_from_server(&self, &server, &table, &table, 2, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_pulsar_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_pulsar_limits(void)
{
    asig_sample *samples = malloc(3 * sizeof(asig_sample));
    assert(samples);
    samples[0] = .3;
    samples[1] = .2;
    samples[2] = .1;
    asig_table table, outtable;
    asig_table_init(&table, samples, 2, 48000);
    asig_table_init(&outtable, samples, 2, 48000);
    asig_sample controls[64];
    asig_stream source;
    asig_stream_init(&source, 64, controls, NULL, NULL);
    asig_pulsar self;
    assert(asig_pulsar_init(&self, 48000, 64, &table, &table, 2, NULL) == ASIG_OK);
    const double extremes[] = {-1e30, 1e30, NAN, INFINITY, -INFINITY, -1, 0, 1};
    for (size_t j = 0; j < sizeof(extremes) / sizeof(extremes[0]); j++)
    {
        for (int i = 0; i < 64; i++)
        {
            controls[i] = extremes[j];
        }

        assert(asig_pulsar_set_freq(&self, extremes[j], j % 2 ? &source : NULL) == ASIG_OK);
        assert(asig_pulsar_set_phase(&self, extremes[j], j % 2 ? &source : NULL) == ASIG_OK);
        assert(asig_pulsar_set_frac(&self, extremes[j], j % 2 ? &source : NULL) == ASIG_OK);
        asig_pulsar_process(&self);
    }

    table.size = 1;
    outtable.size = 1;
    asig_pulsar_process(&self);
    table.data = NULL;
    asig_pulsar_process(&self);
    asig_pulsar_destroy(&self);
    free(samples);
}

/* Fm configuration snapshots and native scheduler integration. */
static void test_fm_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_fm self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_fm_init_from_server(&self, &server, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_fm_process(&self);
        asig_fm_destroy(&self);
    }

    assert(asig_fm_init_from_server(&self, &server, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_fm_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

/* CrossFm configuration snapshots and native scheduler integration. */
static void test_cross_fm_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_cross_fm self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_cross_fm_init_from_server(&self, &server, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_cross_fm_process(&self);
        asig_cross_fm_destroy(&self);
    }

    assert(asig_cross_fm_init_from_server(&self, &server, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_cross_fm_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

/* Blit configuration snapshots and native scheduler integration. */
static void test_blit_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_blit self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_blit_init_from_server(&self, &server, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_blit_process(&self);
        asig_blit_destroy(&self);
    }

    assert(asig_blit_init_from_server(&self, &server, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_blit_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

/* Rossler configuration snapshots and native scheduler integration. */
static void test_rossler_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_rossler self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_rossler_init_from_server(&self, &server, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_rossler_process(&self);
        asig_rossler_destroy(&self);
    }

    assert(asig_rossler_init_from_server(&self, &server, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_rossler_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

/* RosslerAlt configuration snapshots and native scheduler integration. */
static void test_rossler_alt_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_rossler producer;
    asig_rossler_alt self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_rossler_init_from_server(&producer, &server, NULL) == ASIG_OK);
        assert(asig_rossler_alt_init_from_server(&self, &server, &producer, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.output.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.output.base.bufsize == (factor == 2 ? 128 : 32));
        asig_rossler_alt_process(&self);
        asig_rossler_alt_destroy(&self);
        asig_rossler_destroy(&producer);
    }

    assert(asig_rossler_init_from_server(&producer, &server, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &producer.base.stream) == ASIG_OK);
    asig_object_play(&producer.base);
    assert(asig_rossler_alt_init_from_server(&self, &server, &producer, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.output.base.stream) == ASIG_OK);
    asig_stream_start(&self.output.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.output.base.stream.active);
    asig_object_play(&self.output.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.output.base.stream.active);
    asig_rossler_alt_destroy(&self);
    asig_rossler_destroy(&producer);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

/* Lorenz configuration snapshots and native scheduler integration. */
static void test_lorenz_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_lorenz self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_lorenz_init_from_server(&self, &server, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_lorenz_process(&self);
        asig_lorenz_destroy(&self);
    }

    assert(asig_lorenz_init_from_server(&self, &server, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_lorenz_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

/* LorenzAlt configuration snapshots and native scheduler integration. */
static void test_lorenz_alt_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_lorenz producer;
    asig_lorenz_alt self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_lorenz_init_from_server(&producer, &server, NULL) == ASIG_OK);
        assert(asig_lorenz_alt_init_from_server(&self, &server, &producer, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.output.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.output.base.bufsize == (factor == 2 ? 128 : 32));
        asig_lorenz_alt_process(&self);
        asig_lorenz_alt_destroy(&self);
        asig_lorenz_destroy(&producer);
    }

    assert(asig_lorenz_init_from_server(&producer, &server, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &producer.base.stream) == ASIG_OK);
    asig_object_play(&producer.base);
    assert(asig_lorenz_alt_init_from_server(&self, &server, &producer, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.output.base.stream) == ASIG_OK);
    asig_stream_start(&self.output.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.output.base.stream.active);
    asig_object_play(&self.output.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.output.base.stream.active);
    asig_lorenz_alt_destroy(&self);
    asig_lorenz_destroy(&producer);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

/* ChenLee configuration snapshots and native scheduler integration. */
static void test_chen_lee_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_chen_lee self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_chen_lee_init_from_server(&self, &server, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_chen_lee_process(&self);
        asig_chen_lee_destroy(&self);
    }

    assert(asig_chen_lee_init_from_server(&self, &server, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_chen_lee_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

/* ChenLeeAlt configuration snapshots and native scheduler integration. */
static void test_chen_lee_alt_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_chen_lee producer;
    asig_chen_lee_alt self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_chen_lee_init_from_server(&producer, &server, NULL) == ASIG_OK);
        assert(asig_chen_lee_alt_init_from_server(&self, &server, &producer, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.output.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.output.base.bufsize == (factor == 2 ? 128 : 32));
        asig_chen_lee_alt_process(&self);
        asig_chen_lee_alt_destroy(&self);
        asig_chen_lee_destroy(&producer);
    }

    assert(asig_chen_lee_init_from_server(&producer, &server, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &producer.base.stream) == ASIG_OK);
    asig_object_play(&producer.base);
    assert(asig_chen_lee_alt_init_from_server(&self, &server, &producer, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.output.base.stream) == ASIG_OK);
    asig_stream_start(&self.output.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.output.base.stream.active);
    asig_object_play(&self.output.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.output.base.stream.active);
    asig_chen_lee_alt_destroy(&self);
    asig_chen_lee_destroy(&producer);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

/* SumOsc configuration snapshots and native scheduler integration. */
static void test_sum_osc_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_sum_osc self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_sum_osc_init_from_server(&self, &server, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_sum_osc_process(&self);
        asig_sum_osc_destroy(&self);
    }

    assert(asig_sum_osc_init_from_server(&self, &server, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_sum_osc_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

/* SuperSaw configuration snapshots and native scheduler integration. */
static void test_super_saw_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_super_saw self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_super_saw_init_from_server(&self, &server, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_super_saw_process(&self);
        asig_super_saw_destroy(&self);
    }

    assert(asig_super_saw_init_from_server(&self, &server, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_super_saw_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

/* RCOsc configuration snapshots and native scheduler integration. */
static void test_rc_osc_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_rc_osc self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_rc_osc_init_from_server(&self, &server, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_rc_osc_process(&self);
        asig_rc_osc_destroy(&self);
    }

    assert(asig_rc_osc_init_from_server(&self, &server, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_rc_osc_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

/* TableScale configuration snapshots and native scheduler integration. */
static void test_table_scale_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_table_scale self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_table_scale_init_from_server(&self, &server, &table, &outtable, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_table_scale_process(&self);
        asig_table_scale_destroy(&self);
    }

    assert(asig_table_scale_init_from_server(&self, &server, &table, &outtable, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_table_scale_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_table_scale_limits(void)
{
    asig_sample *samples = malloc(3 * sizeof(asig_sample));
    assert(samples);
    samples[0] = .3;
    samples[1] = .2;
    samples[2] = .1;
    asig_table table, outtable;
    asig_table_init(&table, samples, 2, 48000);
    asig_table_init(&outtable, samples, 2, 48000);
    asig_sample controls[64];
    asig_stream source;
    asig_stream_init(&source, 64, controls, NULL, NULL);
    asig_table_scale self;
    assert(asig_table_scale_init(&self, 48000, 64, &table, &outtable, NULL) == ASIG_OK);
    const double extremes[] = {-1e30, 1e30, NAN, INFINITY, -INFINITY, -1, 0, 1};
    for (size_t j = 0; j < sizeof(extremes) / sizeof(extremes[0]); j++)
    {
        for (int i = 0; i < 64; i++)
        {
            controls[i] = extremes[j];
        }

        asig_table_scale_process(&self);
    }

    table.size = 1;
    outtable.size = 1;
    asig_table_scale_process(&self);
    table.data = NULL;
    asig_table_scale_process(&self);
    asig_table_scale_destroy(&self);
    free(samples);
}

/* TableFill configuration snapshots and native scheduler integration. */
static void test_table_fill_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_table_fill self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_table_fill_init_from_server(&self, &server, &table, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_table_fill_process(&self);
        asig_table_fill_destroy(&self);
    }

    assert(asig_table_fill_init_from_server(&self, &server, &table, &source, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_table_fill_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_table_fill_limits(void)
{
    asig_sample *samples = malloc(3 * sizeof(asig_sample));
    assert(samples);
    samples[0] = .3;
    samples[1] = .2;
    samples[2] = .1;
    asig_table table, outtable;
    asig_table_init(&table, samples, 2, 48000);
    asig_table_init(&outtable, samples, 2, 48000);
    asig_sample controls[64];
    asig_stream source;
    asig_stream_init(&source, 64, controls, NULL, NULL);
    asig_table_fill self;
    assert(asig_table_fill_init(&self, 48000, 64, &table, &source, NULL) == ASIG_OK);
    const double extremes[] = {-1e30, 1e30, NAN, INFINITY, -INFINITY, -1, 0, 1};
    for (size_t j = 0; j < sizeof(extremes) / sizeof(extremes[0]); j++)
    {
        for (int i = 0; i < 64; i++)
        {
            controls[i] = extremes[j];
        }

        asig_table_fill_process(&self);
    }

    table.size = 1;
    outtable.size = 1;
    asig_table_fill_process(&self);
    table.data = NULL;
    asig_table_fill_process(&self);
    asig_table_fill_destroy(&self);
    free(samples);
}

/* TableScan configuration snapshots and native scheduler integration. */
static void test_table_scan_server(void)
{
    asig_sample samples[129];
    for (int i = 0; i < 129; i++)
    {
        samples[i] = .3;
    }

    asig_table table, outtable;
    asig_table_init(&table, samples, 19, 44100);
    asig_table_init(&outtable, samples, 19, 44100);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    asig_stream source;
    asig_stream_init(&source, 128, samples, NULL, NULL);
    asig_table_scan self;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        assert(asig_table_scan_init_from_server(&self, &server, &table, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 88200 : 22050));
        assert(self.base.bufsize == (factor == 2 ? 128 : 32));
        asig_table_scan_process(&self);
        asig_table_scan_destroy(&self);
    }

    assert(asig_table_scan_init_from_server(&self, &server, &table, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 1, 1);
    float output[128];
    asig_server_process(&server, output, NULL, NULL);
    for (int block = 0; block < 4; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.base.stream.active);
    asig_table_scan_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_table_scan_limits(void)
{
    asig_sample *samples = malloc(3 * sizeof(asig_sample));
    assert(samples);
    samples[0] = .3;
    samples[1] = .2;
    samples[2] = .1;
    asig_table table, outtable;
    asig_table_init(&table, samples, 2, 48000);
    asig_table_init(&outtable, samples, 2, 48000);
    asig_sample controls[64];
    asig_stream source;
    asig_stream_init(&source, 64, controls, NULL, NULL);
    asig_table_scan self;
    assert(asig_table_scan_init(&self, 48000, 64, &table, NULL) == ASIG_OK);
    const double extremes[] = {-1e30, 1e30, NAN, INFINITY, -INFINITY, -1, 0, 1};
    for (size_t j = 0; j < sizeof(extremes) / sizeof(extremes[0]); j++)
    {
        for (int i = 0; i < 64; i++)
        {
            controls[i] = extremes[j];
        }

        asig_table_scan_process(&self);
    }

    table.size = 1;
    outtable.size = 1;
    asig_table_scan_process(&self);
    table.data = NULL;
    asig_table_scan_process(&self);
    asig_table_scan_destroy(&self);
    free(samples);
}

/* TableScale bounds, guard preservation and reverse arithmetic have explicit reference values. */
static void test_table_scale_arithmetic_limits(void)
{
    asig_sample input[18], output[18], arithmetic[7];
    for (int i = 0; i < 18; i++)
    {
        input[i] = .1 + i * .01;
    }

    for (int i = 0; i < 7; i++)
    {
        arithmetic[i] = i == 0 ? 0 : .2 + i * .01;
    }

    asig_table table, outtable;
    asig_table_init(&table, input, 17, 48000);
    asig_table_init(&outtable, output, 17, 48000);
    asig_stream source;
    asig_stream_init(&source, 7, arithmetic, NULL, NULL);
    asig_table_scale self;
    assert(asig_table_scale_init(&self, 48000, 7, &table, &outtable, NULL) == ASIG_OK);
    for (int mul_mode = 0; mul_mode < 3; mul_mode++)
    {
        for (int add_mode = 0; add_mode < 3; add_mode++)
        {
            for (int i = 0; i < 18; i++)
            {
                output[i] = -123;
            }

            set_arithmetic(&self.base, &source, mul_mode, add_mode);
            asig_table_scale_process(&self);
            int count = mul_mode || add_mode ? 7 : 17;
            for (int i = 0; i < count; i++)
            {
                asig_sample scale = mul_mode ? arithmetic[i] : (asig_sample).7;
                if (mul_mode == 2 && scale < .00001 && scale > -.00001)
                {
                    scale = .00001;
                }

                asig_sample addition = add_mode ? arithmetic[i] : (asig_sample).01;
                asig_sample expected = mul_mode == 2 ? input[i] / scale : scale * input[i];
                expected = add_mode == 2 ? expected - addition : expected + addition;
                near(output[i], expected);
            }

            for (int i = count; i < 18; i++)
            {
                assert(output[i] == -123);
            }
        }
    }

    asig_table_scale_destroy(&self);
}

int main(void)
{
    test_fast_sine_failures();
    test_fast_sine_server();
    test_sine_loop_failures();
    test_sine_loop_server();
    test_osc_failures();
    test_osc_server();
    test_osc_limits();
    test_osc_loop_failures();
    test_osc_loop_server();
    test_osc_loop_limits();
    test_osc_trig_failures();
    test_osc_trig_server();
    test_osc_trig_limits();
    test_phasor_failures();
    test_phasor_server();
    test_pointer_failures();
    test_pointer_server();
    test_pointer_limits();
    test_pointer2_failures();
    test_pointer2_server();
    test_pointer2_limits();
    test_table_index_failures();
    test_table_index_server();
    test_table_index_limits();
    test_lookup_failures();
    test_lookup_server();
    test_lookup_limits();
    test_pulsar_failures();
    test_pulsar_server();
    test_pulsar_limits();
    test_fm_failures();
    test_fm_server();
    test_cross_fm_failures();
    test_cross_fm_server();
    test_blit_failures();
    test_blit_server();
    test_rossler_failures();
    test_rossler_server();
    test_rossler_alt_failures();
    test_rossler_alt_server();
    test_lorenz_failures();
    test_lorenz_server();
    test_lorenz_alt_failures();
    test_lorenz_alt_server();
    test_chen_lee_failures();
    test_chen_lee_server();
    test_chen_lee_alt_failures();
    test_chen_lee_alt_server();
    test_sum_osc_failures();
    test_sum_osc_server();
    test_super_saw_failures();
    test_super_saw_server();
    test_rc_osc_failures();
    test_rc_osc_server();
    test_table_scale_failures();
    test_table_scale_arithmetic_limits();
    test_table_scale_server();
    test_table_scale_limits();
    test_table_fill_failures();
    test_table_fill_server();
    test_table_fill_limits();
    test_table_scan_failures();
    test_table_scan_server();
    test_table_scan_limits();

    return 0;
}
