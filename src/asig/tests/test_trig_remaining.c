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

/* Current reference label for actionable assertion diagnostics. */
static const char *case_name;

/* Assert sample parity against independent original loops. */
static void compare(const asig_sample *actual, const asig_sample *expected, int frames)
{
    for (int i = 0; i < frames; i++)
    {
        if (!(fabs(actual[i] - expected[i]) <= 1e-6))
        {
            fprintf(
                stderr,
                "%s sample %d: actual %.17g expected %.17g\n",
                case_name,
                i,
                (double)actual[i],
                (double)expected[i]
            );
        }

        assert(fabs(actual[i] - expected[i]) <= 1e-6);
    }
}

/* Exercise scalar/audio selection and retain held old-bank sources across edits. */
static void test_iter(void)
{
    asig_sample samples[7] = {0, 1, 1, .5, 1, 0, 1};
    asig_sample values[7] = {1, 2, 3, 4, 5, 6, 7};
    asig_stream input = {0}, audio = {0};
    input.data = samples;
    audio.data = values;
    input.bufsize = audio.bufsize = 7;
    asig_iter self;
    assert(asig_iter_init(&self, 1000, 7, NULL) == ASIG_OK);
    assert(asig_iter_set_input(&self, 0, &input) == ASIG_OK);
    assert(asig_stream_is_valid(&self.completion, 7));
    const asig_iter_value choices[] = {{.2, NULL}, {0, &audio}, {-.3, NULL}};
    assert(asig_iter_set_choice(&self, choices, 3) == ASIG_OK);
    asig_iter_process(&self);
    const asig_sample expected[] = {0, .2, 3, 4, -.3, -.3, .2};
    compare(self.base.data, expected, 7);
    assert(self.completion.data == self.trigs_buffer && self.completion.data[4] == 1);
    asig_iter_destroy(&self);
}

/* Count callback dispatch and its explicit early-abort result. */
typedef struct
{
    int calls;
    int stop;
} callback_state;

static int callback(void *object)
{
    callback_state *state = object;
    state->calls++;

    return state->calls != state->stop;
}

static void test_callback(void)
{
    asig_sample samples[7] = {1, 1, .5, -1, 1, 2, 1};
    asig_stream input = {0};
    input.data = samples;
    input.bufsize = 7;
    asig_trig_func self;
    assert(asig_trig_func_init(&self, 1000, 7, NULL) == ASIG_OK);
    assert(asig_trig_func_set_input(&self, 0, &input) == ASIG_OK);
    callback_state state = {0, 0};
    assert(asig_trig_func_set_callback(&self, callback, &state) == ASIG_OK);
    asig_trig_func_process(&self);
    assert(state.calls == 4);
    state.calls = 0;
    state.stop = 2;
    asig_trig_func_process(&self);
    assert(state.calls == 2);
    asig_trig_func_destroy(&self);
}

/* Track custom-allocator ownership and reject allocations during processing. */
typedef struct
{
    int remaining;
    int live;
} allocator_state;

static void * allocate(void *context, size_t bytes)
{
    allocator_state *state = context;
    if (state->remaining == 0)
    {
        return NULL;
    }

    state->remaining--;
    void *result = malloc(bytes);
    state->live += result != NULL;

    return result;
}

static void * resize(void *context, void *pointer, size_t bytes)
{
    allocator_state *state = context;
    if (state->remaining == 0)
    {
        return NULL;
    }

    state->remaining--;
    void *result = realloc(pointer, bytes);
    if (result && !pointer)
    {
        state->live++;
    }

    return result;
}

static void release(void *context, void *pointer)
{
    allocator_state *state = context;
    if (pointer)
    {
        state->live--;
        free(pointer);
    }
}

static void test_failed_initialization(void)
{
    for (int remaining = 0; remaining < 3; remaining++)
    {
        allocator_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        {
            state.remaining = remaining;
            asig_trig_rand_int self;
            asig_trig_rand_int_init(&self, 1000, 7, &allocator);
            asig_trig_rand_int_destroy(&self);
            asig_trig_rand_int_destroy(&self);
            assert(state.live == 0);
        }

        {
            state.remaining = remaining;
            asig_trig_rand self;
            asig_trig_rand_init(&self, 1000, 7, &allocator);
            asig_trig_rand_destroy(&self);
            asig_trig_rand_destroy(&self);
            assert(state.live == 0);
        }

        {
            state.remaining = remaining;
            asig_trig_choice self;
            asig_trig_choice_init(&self, 1000, 7, &allocator);
            asig_trig_choice_destroy(&self);
            asig_trig_choice_destroy(&self);
            assert(state.live == 0);
        }

        {
            state.remaining = remaining;
            asig_trig_func self;
            asig_trig_func_init(&self, 1000, 7, &allocator);
            asig_trig_func_destroy(&self);
            asig_trig_func_destroy(&self);
            assert(state.live == 0);
        }

        {
            state.remaining = remaining;
            asig_trig_linseg self;
            asig_trig_linseg_init(&self, 1000, 7, &allocator);
            asig_trig_linseg_destroy(&self);
            asig_trig_linseg_destroy(&self);
            assert(state.live == 0);
        }

        {
            state.remaining = remaining;
            asig_trig_expseg self;
            asig_trig_expseg_init(&self, 1000, 7, &allocator);
            asig_trig_expseg_destroy(&self);
            asig_trig_expseg_destroy(&self);
            assert(state.live == 0);
        }

        {
            state.remaining = remaining;
            asig_trig_xnoise self;
            asig_trig_xnoise_init(&self, 1000, 7, &allocator);
            asig_trig_xnoise_destroy(&self);
            asig_trig_xnoise_destroy(&self);
            assert(state.live == 0);
        }

        {
            state.remaining = remaining;
            asig_trig_xnoise_midi self;
            asig_trig_xnoise_midi_init(&self, 1000, 7, &allocator);
            asig_trig_xnoise_midi_destroy(&self);
            asig_trig_xnoise_midi_destroy(&self);
            assert(state.live == 0);
        }

        {
            state.remaining = remaining;
            asig_counter self;
            asig_counter_init(&self, 1000, 7, &allocator);
            asig_counter_destroy(&self);
            asig_counter_destroy(&self);
            assert(state.live == 0);
        }

        {
            state.remaining = remaining;
            asig_thresh self;
            asig_thresh_init(&self, 1000, 7, &allocator);
            asig_thresh_destroy(&self);
            asig_thresh_destroy(&self);
            assert(state.live == 0);
        }

        {
            state.remaining = remaining;
            asig_percent self;
            asig_percent_init(&self, 1000, 7, &allocator);
            asig_percent_destroy(&self);
            asig_percent_destroy(&self);
            assert(state.live == 0);
        }

        {
            state.remaining = remaining;
            asig_timer self;
            asig_timer_init(&self, 1000, 7, &allocator);
            asig_timer_destroy(&self);
            asig_timer_destroy(&self);
            assert(state.live == 0);
        }

        {
            state.remaining = remaining;
            asig_iter self;
            asig_iter_init(&self, 1000, 7, &allocator);
            asig_iter_destroy(&self);
            asig_iter_destroy(&self);
            assert(state.live == 0);
        }

        {
            state.remaining = remaining;
            asig_count self;
            asig_count_init(&self, 1000, 7, &allocator);
            asig_count_destroy(&self);
            asig_count_destroy(&self);
            assert(state.live == 0);
        }

        {
            state.remaining = remaining;
            asig_next_trig self;
            asig_next_trig_init(&self, 1000, 7, &allocator);
            asig_next_trig_destroy(&self);
            asig_next_trig_destroy(&self);
            assert(state.live == 0);
        }

        {
            state.remaining = remaining;
            asig_trig_val self;
            asig_trig_val_init(&self, 1000, 7, &allocator);
            asig_trig_val_destroy(&self);
            asig_trig_val_destroy(&self);
            assert(state.live == 0);
        }
    }
}

static void test_resource_rollback(void)
{
    allocator_state state = {20, 0};
    asig_allocator allocator = {&state, allocate, resize, release};
    asig_sample samples[7] = {1, 0, 1, 1, 0, 0, 0};
    asig_stream source = {0};
    source.data = samples;
    source.bufsize = 7;
    asig_trig_choice choice;
    const asig_sample values[] = {.2, .8};
    assert(asig_trig_choice_init(&choice, 1000, 7, &allocator) == ASIG_OK);
    assert(asig_trig_choice_set_input(&choice, 0, &source) == ASIG_OK);
    assert(asig_trig_choice_set_choice(&choice, values, 2) == ASIG_OK);
    asig_sample *previous = choice.choice;
    state.remaining = 0;
    assert(asig_trig_choice_set_choice(&choice, values, 1) == ASIG_OUT_OF_MEMORY);
    assert(choice.choice == previous && choice.choice_count == 2);
    asig_trig_choice_process(&choice);
    asig_trig_choice_destroy(&choice);
    assert(state.live == 0);

    state.remaining = 20;
    asig_trig_linseg envelope;
    const asig_sample times[] = {0, .01}, targets[] = {.2, .7};
    assert(asig_trig_linseg_init(&envelope, 1000, 7, &allocator) == ASIG_OK);
    assert(asig_trig_linseg_set_input(&envelope, 0, &source) == ASIG_OK);
    assert(asig_trig_linseg_set_points(&envelope, times, targets, 2) == ASIG_OK);
    previous = envelope.pending_points;
    state.remaining = 0;
    assert(asig_trig_linseg_set_points(&envelope, times, targets, 2) == ASIG_OUT_OF_MEMORY);
    assert(envelope.pending_points == previous);
    asig_trig_linseg_process(&envelope);
    assert(envelope.times == previous && !envelope.new_list);
    asig_trig_linseg_destroy(&envelope);
    assert(state.live == 0);
}

/* Check shared draws while preserving the MIDI family's distinct exponential distributions. */

/* Check inactive constructor snapshots across all migrated concrete types. */
static void test_server_snapshots(void)
{
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 64, 2) == ASIG_OK);
    {
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        asig_trig_rand_int self;
        assert(asig_trig_rand_int_init_from_server(&self, &server, NULL) == ASIG_OK);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        assert(!self.base.stream.active && !self.base.stream.server);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        asig_trig_rand_int_destroy(&self);
    }
    {
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        asig_trig_rand self;
        assert(asig_trig_rand_init_from_server(&self, &server, NULL) == ASIG_OK);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        assert(!self.base.stream.active && !self.base.stream.server);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        asig_trig_rand_destroy(&self);
    }
    {
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        asig_trig_choice self;
        assert(asig_trig_choice_init_from_server(&self, &server, NULL) == ASIG_OK);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        assert(!self.base.stream.active && !self.base.stream.server);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        asig_trig_choice_destroy(&self);
    }
    {
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        asig_trig_func self;
        assert(asig_trig_func_init_from_server(&self, &server, NULL) == ASIG_OK);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        assert(!self.base.stream.active && !self.base.stream.server);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        asig_trig_func_destroy(&self);
    }
    {
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        asig_trig_linseg self;
        assert(asig_trig_linseg_init_from_server(&self, &server, NULL) == ASIG_OK);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        assert(!self.base.stream.active && !self.base.stream.server);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        asig_trig_linseg_destroy(&self);
    }
    {
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        asig_trig_expseg self;
        assert(asig_trig_expseg_init_from_server(&self, &server, NULL) == ASIG_OK);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        assert(!self.base.stream.active && !self.base.stream.server);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        asig_trig_expseg_destroy(&self);
    }
    {
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        asig_trig_xnoise self;
        assert(asig_trig_xnoise_init_from_server(&self, &server, NULL) == ASIG_OK);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        assert(!self.base.stream.active && !self.base.stream.server);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        asig_trig_xnoise_destroy(&self);
    }
    {
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        asig_trig_xnoise_midi self;
        assert(asig_trig_xnoise_midi_init_from_server(&self, &server, NULL) == ASIG_OK);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        assert(!self.base.stream.active && !self.base.stream.server);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        asig_trig_xnoise_midi_destroy(&self);
    }
    {
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        asig_counter self;
        assert(asig_counter_init_from_server(&self, &server, NULL) == ASIG_OK);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        assert(!self.base.stream.active && !self.base.stream.server);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        asig_counter_destroy(&self);
    }
    {
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        asig_thresh self;
        assert(asig_thresh_init_from_server(&self, &server, NULL) == ASIG_OK);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        assert(!self.base.stream.active && !self.base.stream.server);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        asig_thresh_destroy(&self);
    }
    {
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        asig_percent self;
        assert(asig_percent_init_from_server(&self, &server, NULL) == ASIG_OK);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        assert(!self.base.stream.active && !self.base.stream.server);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        asig_percent_destroy(&self);
    }
    {
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        asig_timer self;
        assert(asig_timer_init_from_server(&self, &server, NULL) == ASIG_OK);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        assert(!self.base.stream.active && !self.base.stream.server);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        asig_timer_destroy(&self);
    }
    {
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        asig_iter self;
        assert(asig_iter_init_from_server(&self, &server, NULL) == ASIG_OK);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        assert(!self.base.stream.active && !self.base.stream.server);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        asig_iter_destroy(&self);
    }
    {
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        asig_count self;
        assert(asig_count_init_from_server(&self, &server, NULL) == ASIG_OK);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        assert(!self.base.stream.active && !self.base.stream.server);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        asig_count_destroy(&self);
    }
    {
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        asig_next_trig self;
        assert(asig_next_trig_init_from_server(&self, &server, NULL) == ASIG_OK);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        assert(!self.base.stream.active && !self.base.stream.server);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        asig_next_trig_destroy(&self);
    }
    {
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        asig_trig_val self;
        assert(asig_trig_val_init_from_server(&self, &server, NULL) == ASIG_OK);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        assert(!self.base.stream.active && !self.base.stream.server);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 24000 && self.base.bufsize == 32);
        asig_trig_val_destroy(&self);
    }

    asig_server_destroy(&server);
}

int main(int argc, char **argv)
{
    /* Run one existing contract independently when selected by its processor unit. */
    if (argc == 2)
    {
        if (strcmp(argv[1], "iter") == 0)
        {
            test_iter();

            return 0;
        }

        if (strcmp(argv[1], "trig_func") == 0)
        {
            test_callback();

            return 0;
        }

        return 1;
    }

    case_name = "TrigLinseg";

    case_name = "TrigExpseg";

    case_name = "Iter";
    test_iter();
    test_callback();
    test_failed_initialization();
    test_resource_rollback();

    test_server_snapshots();
    puts("remaining trigger references passed");

    return 0;
}
