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
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Event trace and native callbacks used for timing, ordering and reentry checks. */
typedef struct
{
    int offsets[4096];
    int values[4096];
    int count;
    int action;
    asig_pattern *pattern;
    asig_score *score;
    asig_call_after *after;
    asig_call_always *always;
} event_trace;

static void record(event_trace *trace, int value, int offset)
{
    assert(trace->count < 4096);
    trace->values[trace->count] = value;
    trace->offsets[trace->count++] = offset;
}

static void pattern_callback(void *object, int offset)
{
    event_trace *trace = object;
    record(trace,0,offset);
    if (trace->action == 1)
    {
        assert(asig_pattern_process(trace->pattern) == ASIG_INVALID_ARGUMENT);
        assert(asig_pattern_set_time(trace->pattern,1,NULL) == ASIG_OK);
        asig_object_stop(&trace->pattern->base);
        trace->action = 0;
    }
    else if (trace->action == 2)
    {
        asig_pattern_destroy(trace->pattern);
    }
}

static void score_callback(void *object, int value, int offset)
{
    event_trace *trace = object;
    record(trace,value,offset);
    if (trace->action == 1)
    {
        assert(asig_score_process(trace->score) == ASIG_INVALID_ARGUMENT);
    }
    else if (trace->action == 2)
    {
        asig_score_destroy(trace->score);
    }
}

static void after_callback(void *object, int offset)
{
    event_trace *trace = object;
    assert(!trace->after->base.stream.active);
    record(trace,0,offset);
    if (trace->action == 1)
    {
        assert(asig_call_after_process(trace->after) == ASIG_INVALID_ARGUMENT);
        assert(asig_call_after_reset(trace->after) == ASIG_OK);
        asig_object_play(&trace->after->base);
    }
    else if (trace->action == 2)
    {
        asig_call_after_destroy(trace->after);
    }
}

static void always_callback(void *object, int offset)
{
    event_trace *trace = object;
    record(trace,0,offset);
    if (trace->action == 1)
    {
        assert(asig_call_always_process(trace->always) == ASIG_INVALID_ARGUMENT);
    }
    else if (trace->action == 2)
    {
        asig_call_always_destroy(trace->always);
    }
}

/* Independent original timer recurrence, including sample-precision time conversion. */
static void reference_pattern(
    double *elapsed,
    int *initial,
    asig_sample step,
    asig_sample scalar,
    const asig_sample *audio,
    int frames,
    event_trace *trace
)
{
    if (*initial)
    {
        *initial = 0;
        *elapsed = audio ? audio[0] : scalar;
    }

    for (int i = 0; i < frames; i++)
    {
        asig_sample interval = audio ? audio[i] : scalar;
        if (*elapsed >= interval)
        {
            *elapsed = 0;
            record(trace,0,i);
        }
        *elapsed += step;
    }
}

static void test_timer_recurrences(double sample_rate, int frames)
{
    event_trace trace = {0}, expected = {0};
    asig_pattern self;
    assert(asig_pattern_init(&self,sample_rate,frames,.00073,pattern_callback,&trace,NULL) == ASIG_OK);
    trace.pattern = &self;
    asig_sample intervals[64];
    for (int i = 0; i < frames; i++)
    {
        intervals[i] = (asig_sample)(.0001+i*.000013);
    }

    asig_stream source;
    asig_stream_init(&source,frames,intervals,NULL,NULL);
    double elapsed = 0;
    int initial = 1;
    for (int block = 0; block < 120; block++)
    {
        if (block == 20)
        {
            assert(asig_pattern_set_time(&self,.00011,NULL) == ASIG_OK);
        }

        if (block == 40)
        {
            assert(asig_pattern_set_time(&self,0,&source) == ASIG_OK);
        }

        if (block == 70)
        {
            assert(asig_pattern_reset(&self) == ASIG_OK);
            initial = 1;
        }

        if (block == 90)
        {
            assert(asig_pattern_set_time(&self,-.01,NULL) == ASIG_OK);
        }

        trace.count = expected.count = 0;
        reference_pattern(&elapsed,&initial,(asig_sample)(1.0/sample_rate),(asig_sample)self.time,
                          self.time_source ? intervals : NULL,frames,&expected);
        assert(asig_pattern_process(&self) == ASIG_OK);
        assert(trace.count == expected.count && self.current_time == elapsed && self.initial == initial);
        for (int i = 0; i < trace.count; i++)
        {
            assert(trace.offsets[i] == expected.offsets[i]);
        }

        for (int i = 0; i < frames; i++)
        {
            assert(self.base.data[i] == 0);
        }
    }

    assert(asig_pattern_set_time(&self,NAN,NULL) == ASIG_INVALID_ARGUMENT);
    asig_pattern_destroy(&self);
    trace.count = 0;
    asig_call_after after;
    assert(asig_call_after_init(&after,sample_rate,frames,.00073,after_callback,&trace,NULL) == ASIG_OK);
    trace.after = &after;
    elapsed = 0;
    int fired = 0;
    for (int block = 0; block < 120 && !fired; block++)
    {
        asig_object_play(&after.base);
        int expected_offset = -1;
        for (int i = 0; i < frames; i++)
        {
            if (elapsed >= (asig_sample).00073)
            {
                expected_offset = i;
                fired = 1;
                break;
            }

            elapsed += (asig_sample)(1.0/sample_rate);
        }

        assert(asig_call_after_process(&after) == ASIG_OK);
        assert(after.current_time == elapsed);
        assert(trace.count == fired);
        if (fired)
        {
            assert(trace.offsets[0] == expected_offset && !after.base.stream.active);
        }
    }

    assert(fired);
    assert(asig_call_after_reset(&after) == ASIG_OK && after.current_time == 0);
    assert(asig_call_after_set_time(&after,0) == ASIG_OK);
    trace.action = 1;
    asig_object_play(&after.base);
    assert(asig_call_after_process(&after) == ASIG_OK);
    assert(after.current_time == 0 && after.base.stream.active);
    trace.action = 0;
    asig_call_after_destroy(&after);
}

static void test_score(void)
{
    asig_sample samples[] = {-99,0,.9,1.9,1.1,-1.9,NAN,INFINITY,1e30f,2,2};
    asig_stream input;
    asig_stream_init(&input,11,samples,NULL,NULL);
    event_trace trace = {0};
    asig_score self;
    assert(asig_score_init(&self,48000,11,&input,score_callback,&trace,NULL) == ASIG_OK);
    trace.score = &self;
    trace.action = 1;
    assert(asig_score_process(&self) == ASIG_OK);
    int values[] = {0,1,-1,2};
    int offsets[] = {1,3,5,9};
    assert(trace.count == 4 && self.last_value == 2);
    for (int i = 0; i < 4; i++)
    {
        assert(trace.values[i] == values[i] && trace.offsets[i] == offsets[i]);
    }

    trace.count = 0;
    asig_sample replacement[11];
    for (int i = 0; i < 11; i++)
    {
        replacement[i] = 2;
    }

    asig_stream other;
    asig_stream_init(&other,11,replacement,NULL,NULL);
    assert(asig_score_set_input(&self,&other) == ASIG_OK);
    assert(asig_score_process(&self) == ASIG_OK && trace.count == 0);
    assert(asig_score_set_input(&self,NULL) == ASIG_INVALID_ARGUMENT);
    asig_score_destroy(&self);
}

/* Allocator instrumentation verifies core callbacks never allocate and failures clean up. */
typedef struct
{
    int fail;
    int calls;
    int live;
} allocation_state;

static void *allocate(void *context, size_t size)
{
    allocation_state *state = context;
    state->calls++;
    if (state->fail)
    {
        return NULL;
    }

    void *result = malloc(size);
    if (result)
    {
        state->live++;
    }

    return result;
}

static void *resize(void *context, void *pointer, size_t size)
{
    allocation_state *state = context;
    int had_pointer = pointer != NULL;
    state->calls++;
    if (state->fail)
    {
        return NULL;
    }

    void *result = realloc(pointer,size);
    if (result && !had_pointer)
    {
        state->live++;
    }

    return result;
}

static void release(void *context, void *pointer)
{
    allocation_state *state = context;
    if (pointer)
    {
        state->live--;
        free(pointer);
    }
}

static void test_callbacks_and_allocations(void)
{
    asig_sample samples[7] = {0,1,0,1,0,1,0};
    asig_stream input;
    asig_stream_init(&input,7,samples,NULL,NULL);
    allocation_state state = {1,0,0};
    asig_allocator allocator = {&state,allocate,resize,release};
    asig_pattern pattern;
    asig_score score;
    asig_call_after after;
    asig_call_always always;
    assert(asig_pattern_init(&pattern,48000,7,0,NULL,NULL,&allocator) == ASIG_OUT_OF_MEMORY);
    assert(asig_score_init(&score,48000,7,&input,NULL,NULL,&allocator) == ASIG_OUT_OF_MEMORY);
    assert(asig_call_after_init(&after,48000,7,0,NULL,NULL,&allocator) == ASIG_OUT_OF_MEMORY);
    assert(asig_call_always_init(&always,48000,7,NULL,NULL,&allocator) == ASIG_OUT_OF_MEMORY);
    asig_pattern_destroy(&pattern);
    asig_score_destroy(&score);
    asig_call_after_destroy(&after);
    asig_call_always_destroy(&always);
    assert(state.live == 0);
    for (int action = 0; action < 3; action++)
    {
        state.fail = 0;
        event_trace trace = {0};
        trace.pattern = &pattern;
        trace.score = &score;
        trace.after = &after;
        trace.always = &always;
        trace.action = action;
        assert(asig_pattern_init(&pattern,48000,7,0,pattern_callback,&trace,&allocator) == ASIG_OK);
        assert(asig_score_init(&score,48000,7,&input,score_callback,&trace,&allocator) == ASIG_OK);
        assert(asig_call_after_init(&after,48000,7,0,after_callback,&trace,&allocator) == ASIG_OK);
        assert(asig_call_always_init(&always,48000,7,always_callback,&trace,&allocator) == ASIG_OK);
        int calls = state.calls;
        assert(asig_pattern_process(&pattern) == ASIG_OK);
        assert(action == 2 ? !pattern.base.data : trace.count == 7);
        trace.count = 0;
        trace.action = action;
        assert(asig_score_process(&score) == ASIG_OK);
        assert(action == 2 ? !score.base.data : trace.count == 7);
        trace.count = 0;
        trace.action = action;
        assert(asig_call_after_process(&after) == ASIG_OK);
        assert(trace.count == 1);
        trace.count = 0;
        trace.action = action;
        assert(asig_call_always_process(&always) == ASIG_OK && trace.count == 1);
        assert(trace.offsets[0] == 0);
        assert(calls == state.calls);
        asig_pattern_destroy(&pattern);
        asig_score_destroy(&score);
        asig_call_after_destroy(&after);
        asig_call_always_destroy(&always);
        assert(state.live == 0);
    }

    assert(asig_pattern_init(&pattern,48000,7,NAN,NULL,NULL,NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_call_after_init(&after,48000,7,INFINITY,NULL,NULL,NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_score_init(&score,48000,7,NULL,NULL,NULL,NULL) == ASIG_INVALID_ARGUMENT);
}

static void test_snapshots_and_scheduling(void)
{
    asig_server server;
    assert(asig_server_init(&server,NULL) == ASIG_OK);
    assert(asig_server_configure(&server,8000,18,2) == ASIG_OK);
    asig_sample samples[36] = {0};
    asig_stream input;
    asig_stream_init(&input,36,samples,NULL,NULL);
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server,factor) == ASIG_OK);
        asig_pattern pattern;
        asig_score score;
        asig_call_after after;
        asig_call_always always;
        assert(asig_pattern_init_from_server(&pattern,&server,.01,NULL,NULL,NULL) == ASIG_OK);
        assert(asig_score_init_from_server(&score,&server,&input,NULL,NULL,NULL) == ASIG_OK);
        assert(asig_call_after_init_from_server(&after,&server,.01,NULL,NULL,NULL) == ASIG_OK);
        assert(asig_call_always_init_from_server(&always,&server,NULL,NULL,NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(pattern.base.sr == (factor == 2 ? 16000 : 4000));
        assert(pattern.base.bufsize == (factor == 2 ? 36 : 9));
        assert(score.base.sr == pattern.base.sr && score.base.bufsize == pattern.base.bufsize);
        assert(after.base.sr == pattern.base.sr && after.base.bufsize == pattern.base.bufsize);
        assert(always.base.sr == pattern.base.sr && always.base.bufsize == pattern.base.bufsize);
        asig_pattern_destroy(&pattern);
        asig_score_destroy(&score);
        asig_call_after_destroy(&after);
        asig_call_always_destroy(&always);
    }

    event_trace trace = {0};
    asig_call_always self;
    assert(asig_call_always_init_from_server(&self,&server,always_callback,&trace,NULL) == ASIG_OK);
    assert(asig_server_add(&server,&self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream,1,2,0,0);
    float output[36];
    asig_server_process(&server,output,NULL,NULL);
    assert(trace.count == 0);
    asig_server_process(&server,output,NULL,NULL);
    asig_server_process(&server,output,NULL,NULL);
    assert(trace.count == 2 && !self.base.stream.active);
    asig_server_process(&server,output,NULL,NULL);
    assert(trace.count == 2);
    asig_call_always_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

int main(int argc, char **argv)
{
    /* Run one existing contract independently when selected by its processor unit. */
    if (argc == 2)
    {
        if (strcmp(argv[1], "pattern") == 0)
        {
            test_timer_recurrences(8000, 17);

            return 0;
        }

        if (strcmp(argv[1], "score") == 0)
        {
            test_score();

            return 0;
        }

        if (strcmp(argv[1], "call_after") == 0)
        {
            test_callbacks_and_allocations();

            return 0;
        }

        if (strcmp(argv[1], "call_always") == 0)
        {
            test_callbacks_and_allocations();

            return 0;
        }

        return 1;
    }

    double rates[] = {8000,44100,48000};
    int sizes[] = {1,7,64};
    for (int r = 0; r < 3; r++)
    {
        for (int f = 0; f < 3; f++)
        {
            test_timer_recurrences(rates[r],sizes[f]);
        }
    }

    test_score();
    test_callbacks_and_allocations();
    test_snapshots_and_scheduling();

    return 0;
}
