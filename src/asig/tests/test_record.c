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
#include <stdlib.h>
#include <string.h>

/* Failure injection and render-time allocation accounting. */
typedef struct
{
    int calls;
    int remaining;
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
    if (state->remaining-- == 0)
    {
        return NULL;
    }

    int fresh = memory == NULL;
    void *result = realloc(memory,bytes);
    state->live += fresh && result != NULL;

    return result;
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

static void near(double actual, double expected)
{
#ifdef ASIG_USE_DOUBLE
    assert(fabs(actual-expected) <= 1e-12*(1+fabs(expected)));
#else
    assert(fabs(actual-expected) <= 2e-6*(1+fabs(expected)));
#endif // ASIG_USE_DOUBLE
}

/* Original input-order summation, channel folding and full-chunk clearing. */
static void test_record(int frames)
{
    asig_sample a[64], b[64];
    asig_stream first, second;
    asig_stream_init(&first,frames,a,NULL,NULL);
    asig_stream_init(&second,frames,b,NULL,NULL);
    const asig_stream *inputs[] = {&first,&second,&first};
    for (int channels = 1; channels <= 4; channels++)
    {
        for (int buffering = 1; buffering <= 4; buffering++)
        {
            allocation_state state = {0,-1,0};
            asig_allocator allocator = {&state,allocate,resize,release};
            asig_record self;
            asig_sample expected[1024] = {0};
            assert(asig_record_init(&self,8000,frames,channels,buffering,inputs,3,&allocator) == ASIG_OK);
            int calls = state.calls;
            int count = 0;
            for (int block = 0; block < 31; block++)
            {
                for (int i = 0; i < frames; i++)
                {
                    a[i] = sin((block*frames+i)*.03);
                    b[i] = .3*cos((block*frames+i)*.13);
                }

                int total = channels*frames*buffering;
                if (count == buffering)
                {
                    memset(expected,0,(size_t)total*sizeof(*expected));
                    count = 0;
                }

                int offset = frames*channels*count;
                for (int j = 0; j < 3; j++)
                {
                    for (int i = 0; i < frames; i++)
                    {
                        expected[i*channels+j%channels+offset] += inputs[j]->data[i];
                    }
                }

                count++;
                asig_record_process(&self);
                assert(state.calls == calls);
                for (int i = 0; i < total; i++)
                {
                    near(self.buffer[i],expected[i]);
                }

                size_t items = 0;
                const asig_sample *chunk = asig_record_get_chunk(&self,&items);
                assert((chunk != NULL) == (count == buffering));
                assert(items == (count == buffering ? (size_t)total : 0));
            }

            const asig_stream **previous = self.inputs;
            state.remaining = 0;
            assert(asig_record_set_inputs(&self,inputs,2) == ASIG_OUT_OF_MEMORY);
            assert(self.inputs == previous && self.input_count == 3);
            asig_record_destroy(&self);
            assert(state.live == 0);
        }
    }
}

/* Compare fixed/indefinite histories, append-on-restart semantics and change timestamps. */

/* Independently apply the nine existing audio arithmetic modes to the original read output. */

/* Compare original playback phases, early stopping, loop wrap and completion pulse tails. */

/* Failed constructors release every completed allocation and remain safe to destroy twice. */
static void test_failures(void)
{
    asig_sample values[7] = {0};
    int64_t times[] = {0,2};
    asig_stream source;
    asig_stream_init(&source,7,values,NULL,NULL);
    const asig_stream *inputs[] = {&source};
    for (int failure = 0; failure < 3; failure++)
    {
        allocation_state state = {0,failure,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_record self;
        assert(asig_record_init(&self,8000,7,2,3,inputs,1,&allocator) == ASIG_OUT_OF_MEMORY);
        asig_record_destroy(&self);
        asig_record_destroy(&self);
        assert(state.live == 0);
    }

    for (int failure = 0; failure < 2; failure++)
    {
        allocation_state state = {0,failure,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_control_rec self;
        assert(asig_control_rec_init(&self,8000,7,&source,1000,0,&allocator) == ASIG_OUT_OF_MEMORY);
        asig_control_rec_destroy(&self);
        asig_control_rec_destroy(&self);
        assert(state.live == 0);
    }

    for (int failure = 0; failure < 2; failure++)
    {
        allocation_state state = {0,failure,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_notein_rec self;
        assert(asig_notein_rec_init(&self,8000,7,&source,&source,&allocator) == ASIG_OUT_OF_MEMORY);
        asig_notein_rec_destroy(&self);
        asig_notein_rec_destroy(&self);
        assert(state.live == 0);
    }

    for (int failure = 0; failure < 3; failure++)
    {
        allocation_state state = {0,failure,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_control_read self;
        assert(asig_control_read_init(&self,8000,7,values,2,1000,1,4,&allocator) == ASIG_OUT_OF_MEMORY);
        asig_control_read_destroy(&self);
        asig_control_read_destroy(&self);
        assert(state.live == 0);
    }

    for (int failure = 0; failure < 4; failure++)
    {
        allocation_state state = {0,failure,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_notein_read self;
        assert(asig_notein_read_init(&self,8000,7,values,2,times,2,1,&allocator) == ASIG_OUT_OF_MEMORY);
        asig_notein_read_destroy(&self);
        asig_notein_read_destroy(&self);
        assert(state.live == 0);
    }
}

/* History growth failures preserve data and unprepared rendering cannot overrun its capacity. */
static void test_history_failures(void)
{
    allocation_state state = {0,-1,0};
    asig_allocator allocator = {&state,allocate,resize,release};
    asig_sample values[7] = {1,2,3,4,5,6,7};
    asig_stream source;
    asig_stream_init(&source,7,values,NULL,NULL);
    asig_control_rec control;
    asig_notein_rec notes;
    assert(asig_control_rec_init(&control,8000,7,&source,8000,0,&allocator) == ASIG_OK);
    assert(asig_notein_rec_init(&notes,8000,7,&source,&source,&allocator) == ASIG_OK);
    asig_control_rec_process(&control);
    asig_notein_rec_process(&notes);
    assert(control.count == 7 && notes.count == 7);
    asig_sample *previous_values = control.buffer;
    asig_notein_event *previous_events = notes.events;
    state.remaining = 0;
    assert(asig_control_rec_prepare(&control) == ASIG_OUT_OF_MEMORY);
    assert(control.buffer == previous_values && control.count == 7);
    state.remaining = 0;
    assert(asig_notein_rec_prepare(&notes) == ASIG_OUT_OF_MEMORY);
    assert(notes.events == previous_events && notes.count == 7);
    int calls = state.calls;
    asig_control_rec_process(&control);
    asig_notein_rec_process(&notes);
    assert(state.calls == calls);
    assert(control.status == ASIG_OUT_OF_MEMORY && notes.status == ASIG_OUT_OF_MEMORY);
    assert(control.count == 7 && notes.count == 7);
    assert(control.time == 7 && notes.time == 7);
    state.remaining = -1;
    assert(asig_control_rec_prepare(&control) == ASIG_OK);
    assert(asig_notein_rec_prepare(&notes) == ASIG_OK);
    asig_control_rec_process(&control);
    asig_notein_rec_process(&notes);
    assert(control.count == 14 && notes.count == 14);
    for (int i = 0; i < 14; i++)
    {
        near(control.buffer[i],values[i%7]);
        near(notes.events[i].pitch,values[i%7]);
    }

    asig_control_rec_destroy(&control);
    asig_notein_rec_destroy(&notes);
    assert(state.live == 0);
}

/* Setters prepare replacements before committing buffers, counters, interpolation or pulse descriptors. */
static void test_reader_failures(void)
{
    allocation_state state = {0,-1,0};
    asig_allocator allocator = {&state,allocate,resize,release};
    asig_sample values[] = {1,2,3};
    int64_t times[] = {0,2,4};
    asig_control_read control;
    asig_notein_read notes;
    assert(asig_control_read_init(&control,8000,7,values,3,1000,1,4,&allocator) == ASIG_OK);
    assert(asig_notein_read_init(&notes,8000,7,values,3,times,3,1,&allocator) == ASIG_OK);
    asig_control_read_process(&control);
    asig_notein_read_process(&notes);
    asig_sample *previous = control.values;
    size_t count = control.count;
    uint64_t time = control.time;
    const asig_stream *trigger = asig_control_read_get_trigger(&control);
    state.remaining = 0;
    assert(asig_control_read_set_values(&control,values,2) == ASIG_OUT_OF_MEMORY);
    assert(control.values == previous && control.count == count && control.time == time);
    assert(asig_control_read_set_rate(&control,0) == ASIG_INVALID_ARGUMENT);
    assert(asig_control_read_set_rate(&control,8001) == ASIG_INVALID_ARGUMENT);
    assert(control.rate == 1000 && control.modulo == 8);
    assert(asig_control_read_set_interp(&control,5) == ASIG_INVALID_ARGUMENT);
    assert(control.interp == 4);
    assert(asig_control_read_set_loop(&control,2) == ASIG_INVALID_ARGUMENT);
    int64_t *previous_times = notes.timestamps;
    asig_sample *previous_notes = notes.values;
    count = notes.count;
    time = notes.time;
    state.remaining = 0;
    assert(asig_notein_read_set_timestamps(&notes,times,2) == ASIG_OUT_OF_MEMORY);
    state.remaining = 0;
    assert(asig_notein_read_set_values(&notes,values,2) == ASIG_OUT_OF_MEMORY);
    assert(notes.values == previous_notes && notes.timestamps == previous_times);
    assert(notes.count == count && notes.time == time);
    assert(asig_notein_read_set_values(&notes,values,0) == ASIG_INVALID_ARGUMENT);
    assert(asig_notein_read_set_timestamps(&notes,times,0) == ASIG_INVALID_ARGUMENT);
    state.remaining = -1;
    assert(asig_control_read_set_values(&control,values,2) == ASIG_OK);
    assert(asig_control_read_get_trigger(&control) == trigger);
    assert(asig_notein_read_set_values(&notes,values,1) == ASIG_OK);
    assert(notes.size == 1 && notes.value == 0 && notes.time == 0);
    assert(asig_notein_read_set_timestamps(&notes,times,2) == ASIG_OK);
    assert(notes.size == 1);
    asig_control_read_destroy(&control);
    asig_notein_read_destroy(&notes);
    assert(state.live == 0);
}

int main(int argc, char **argv)
{
    /* Run one existing contract independently when selected by its processor unit. */
    if (argc == 2)
    {
        if (strcmp(argv[1], "record") == 0)
        {
            test_record(17);

            return 0;
        }

        return 1;
    }

    int frames[] = {1,7,64};
    for (int i = 0; i < 3; i++)
    {
        test_record(frames[i]);

    }

    test_failures();
    test_history_failures();
    test_reader_failures();

    return 0;
}
