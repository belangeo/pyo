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

#include <assert.h>
#include <float.h>
#include <math.h>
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

static void metro_timing(void)
{
    for (int frames = 1; frames <= 17; frames += 4)
    {
        for (int voice = 0; voice < 3; voice++)
        {
            asig_metro metro;
            assert(asig_metro_init(&metro, 48000, frames, voice / 3.0, NULL) == ASIG_OK);
            assert(!metro.base.stream.active);
            assert(asig_metro_set_time(&metro, 13.7 / 48000) == ASIG_OK);
            double clock = 0;
            int armed = 1;
            for (int block = 0; block < 10000; block++)
            {
                asig_metro_process(&metro);
                for (int i = 0; i < frames; i++)
                {
                    int expected = 0;
                    if (clock >= 13.7 / 48000)
                    {
                        clock -= 13.7 / 48000;
                        armed = 1;
                    }
                    else if (armed && clock >= (13.7 / 48000) * (voice / 3.0))
                    {
                        expected = 1;
                        armed = 0;
                    }

                    assert(metro.base.data[i] == expected);
                    clock += 1.0 / 48000;
                }
            }

            double before = metro.current_time;
            int flag = metro.flag;
            asig_metro_stop(&metro);
            asig_metro_play(&metro);
            assert(metro.current_time == before && metro.flag == flag);
            assert(asig_metro_set_time(&metro, NAN) == ASIG_INVALID_ARGUMENT);
            assert(asig_metro_set_time(&metro, 0) == ASIG_INVALID_ARGUMENT);
            assert(metro.time == 13.7 / 48000);
            asig_metro_destroy(&metro);
        }
    }

    asig_metro metro;
    asig_sample values[] = {NAN, INFINITY, 0, -1, 1};
    asig_stream control;
    asig_stream_init(&control, 5, values, NULL, NULL);
    assert(asig_metro_init(&metro, 48000, 5, 0, NULL) == ASIG_OK);
    assert(asig_metro_set_time_stream(&metro, &control) == ASIG_OK);
    asig_metro_process(&metro);
    for (int i = 0; i < 4; i++)
    {
        assert(metro.base.data[i] == 0);
    }

    assert(metro.base.data[4] == 1 && isfinite(metro.current_time));
    assert(asig_metro_set_time(&metro, .5 / 48000) == ASIG_OK);
    asig_metro_process(&metro);
    for (int i = 0; i < 5; i++)
    {
        assert(metro.base.data[i] == 0);
    }

    asig_metro_destroy(&metro);
    assert(asig_metro_init(&metro, 1e-308, 5, 0, NULL) == ASIG_OK);
    assert(asig_metro_set_time_stream(&metro, &control) == ASIG_OK);
    for (int i = 0; i < 5; i++)
    {
        values[i] = NAN;
    }

    asig_metro_process(&metro);
    assert(isfinite(metro.current_time));
    asig_metro_destroy(&metro);
    assert(asig_metro_init(&metro, 48000, 5, 1, NULL) == ASIG_INVALID_ARGUMENT);
    asig_metro_destroy(&metro);
}

static void interpolation_boundaries(void)
{
    asig_sample data[] = {2, 7, -3, 4, 11};
    assert(asig_interpolation_select(0) == asig_interpolation_select(2));
    assert(!asig_interpolation_select(-1) && !asig_interpolation_select(5));
    for (int mode = 1; mode <= 4; mode++)
    {
        asig_interpolation_fn interpolate = asig_interpolation_select(mode);
        assert(interpolate(NULL, 0, 0, 4) == 0);
        assert(interpolate(data, 5, 0, 4) == 0);
        assert(interpolate(data, 4, 0, 4) == 11);
        assert(interpolate(data, 1, 0, 1) == (mode == 4 ? 2 : 7));
        assert(interpolate(data, 2, 0, 2) == -3);
        if (mode != 1)
        {
            assert(fabs(interpolate(data, 0, (asig_sample).5, 4) - (mode == 4 ? 5.4375 : 4.5)) < 1e-6);
        }
    }
}

static void envelope_events(void)
{
    asig_sample input[8] = {0}, dur[8] = {0};
    asig_sample data[] = {2, 4, 6, 8, 19};
    asig_stream source, duration;
    asig_table table;
    asig_stream_init(&source, 8, input, NULL, NULL);
    asig_stream_init(&duration, 8, dur, NULL, NULL);
    asig_table_init(&table, data, 4, 8);
    for (int offset = 0; offset < 8; offset++)
    {
        asig_trig_env env;
        assert(asig_trig_env_init(&env, 8, 8, &source, &table, NULL) == ASIG_OK);
        assert(asig_trig_env_set_dur(&env, .5) == ASIG_OK);
        memset(input, 0, sizeof(input));
        input[offset] = 1;
        asig_trig_env_process(&env);
        for (int i = 0; i < 8; i++)
        {
            int distance = i - offset;
            asig_sample expected = distance >= 0 && distance <= 4 ? data[distance] : 0;
            assert(env.base.data[i] == expected);
            assert(env.triggers[i] == (distance == 4));
        }

        memset(input, 0, sizeof(input));
        asig_trig_env_process(&env);
        for (int i = 0; i < 8; i++)
        {
            int distance = 8 + i - offset;
            assert(env.base.data[i] == (distance <= 4 ? data[distance] : 0));
            assert(env.triggers[i] == (distance == 4));
        }

        assert(asig_trig_env_get_completion(&env)->data == env.triggers);
        assert(!env.completion.process && !env.completion.server);
        asig_trig_env_destroy(&env);
    }

    asig_trig_env env;
    assert(asig_trig_env_init(&env, 8, 8, &source, &table, NULL) == ASIG_OK);
    assert(asig_trig_env_set_dur(&env, .5) == ASIG_OK);
    asig_sample events[] = {(asig_sample).5, -1, 2, NAN, 1, 1, 1, 1};
    memcpy(input, events, sizeof(events));
    asig_trig_env_process(&env);
    for (int i = 0; i < 8; i++)
    {
        assert(env.base.data[i] == (i < 4 ? 0 : 2));
        assert(env.triggers[i] == 0);
    }

    /* Retrigger before, at, and after the strict endpoint completion sample. */
    for (int retrigger = 3; retrigger <= 5; retrigger++)
    {
        memset(input, 0, sizeof(input));
        input[0] = input[retrigger] = 1;
        asig_trig_env_process(&env);
        for (int i = 0; i < 8; i++)
        {
            int distance = i < retrigger ? i : i - retrigger;
            assert(env.base.data[i] == (distance <= 4 ? data[distance] : 0));
            assert(env.triggers[i] == (distance == 4));
        }
    }

    assert(asig_trig_env_set_dur_stream(&env, &duration) == ASIG_OK);
    for (int i = 0; i < 8; i++)
    {
        input[i] = 1;
        dur[i] = i == 0 ? NAN : i == 1 ? INFINITY : i == 2 ? -1 : i == 3 ? 0 : (asig_sample).5;
    }

    asig_trig_env_process(&env);
    for (int i = 0; i < 8; i++)
    {
        assert(env.base.data[i] == (i < 4 ? 0 : 2));
        assert(env.triggers[i] == 0);
    }

    assert(asig_trig_env_set_dur(&env, NAN) == ASIG_INVALID_ARGUMENT);
    assert(env.dur_stream == &duration);
    assert(asig_trig_env_set_interp(&env, 8) == ASIG_INVALID_ARGUMENT);
    assert(env.interp == 2);
    asig_stream short_source = source;
    short_source.bufsize = 7;
    assert(asig_trig_env_set_input(&env, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(env.input == &source);
    assert(asig_trig_env_set_dur_stream(&env, &short_source) == ASIG_INVALID_ARGUMENT);
    memset(input, 0, sizeof(input));
    input[0] = 1;
    dur[0] = (asig_sample).5;
    asig_object_set_mul(&env.base, 3);
    asig_object_set_add(&env.base, 1);
    asig_trig_env_process(&env);
    assert(env.base.data[4] == 58 && env.triggers[4] == 1);
    asig_trig_env_stop(&env);
    for (int i = 0; i < 8; i++)
    {
        assert(env.base.data[i] == 0 && env.triggers[i] == 0);
    }

    asig_trig_env_destroy(&env);
}

static void resize_and_latch(void)
{
    asig_sample input = 1, control = 1;
    asig_sample data[] = {1, 2, 3, 4, 9};
    asig_table table;
    asig_stream source, duration;
    asig_table_init(&table, data, 4, 8);
    asig_stream_init(&source, 1, &input, NULL, NULL);
    asig_stream_init(&duration, 1, &control, NULL, NULL);
    asig_trig_env env;
    assert(asig_trig_env_init(&env, 8, 1, &source, &table, NULL) == ASIG_OK);
    asig_trig_env_set_dur_stream(&env, &duration);
    asig_trig_env_process(&env);
    input = 0;
    control = NAN;
    asig_trig_env_process(&env);
    assert(env.pointer_pos == 1 && env.active);
    asig_trig_env_stop(&env);
    asig_trig_env_play(&env);
    assert(env.pointer_pos == 1 && env.active);
    asig_trig_env_process(&env);
    assert(env.pointer_pos == 1.5);
    const asig_stream *stable = asig_trig_env_get_completion(&env);
    table.size = 1;
    asig_trig_env_process(&env);
    assert(env.base.data[0] == 0 && env.triggers[0] == 1 && !env.active);
    assert(asig_trig_env_get_completion(&env) == stable);
    asig_trig_env_process(&env);
    assert(env.triggers[0] == 0);
    input = 1;
    assert(asig_trig_env_set_dur(&env, DBL_MAX) == ASIG_OK);
    asig_trig_env_process(&env);
    assert(!env.active && env.triggers[0] == 0);
    asig_trig_env_destroy(&env);
}

static void allocations(void)
{
    asig_sample pulse = 1, data[] = {1, 1};
    asig_stream source;
    asig_table table;
    asig_stream_init(&source, 1, &pulse, NULL, NULL);
    asig_table_init(&table, data, 1, 48000);
    for (int failure = 0; failure < 3; failure++)
    {
        allocation_state state = {failure, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_trig_env env;
        asig_status result = asig_trig_env_init(&env, 48000, 1, &source, &table, &allocator);
        if (failure < 2)
        {
            assert(result == ASIG_OUT_OF_MEMORY);
        }
        else
        {
            assert(result == ASIG_OK);
            int calls = state.calls;
            for (int block = 0; block < 100; block++)
            {
                asig_trig_env_process(&env);
            }

            assert(state.calls == calls);
        }

        asig_trig_env_destroy(&env);
        asig_trig_env_destroy(&env);
        assert(state.live == 0);
    }

    for (int failure = 0; failure < 2; failure++)
    {
        allocation_state state = {failure, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_metro metro;
        asig_status result = asig_metro_init(&metro, 48000, 1, 0, &allocator);
        assert(result == (failure ? ASIG_OK : ASIG_OUT_OF_MEMORY));
        if (result == ASIG_OK)
        {
            int calls = state.calls;
            asig_metro_process(&metro);
            assert(state.calls == calls);
        }

        asig_metro_destroy(&metro);
        assert(state.live == 0);
    }
}

int main(int argc, char **argv)
{
    /* Run one existing contract independently when selected by its processor unit. */
    if (argc == 2)
    {
        if (strcmp(argv[1], "trig_env") == 0)
        {
            envelope_events();

            return 0;
        }

        return 1;
    }

    metro_timing();
    interpolation_boundaries();
    envelope_events();
    resize_and_latch();
    allocations();
    puts("Trigger timing, interpolation, ownership and allocation tests passed.");
    return 0;
}
