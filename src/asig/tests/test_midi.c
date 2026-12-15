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

/* Supply independent event stimuli, including unrelated messages and multiple program changes. */

/* Callback traces remain independent from native scanner state. */
typedef struct
{
    int changes;
    int prints;
    int raws;
    int numbers[16];
    int channels[16];
} callback_trace;

static void on_change(void *object, int number, int value, int channel)
{
    callback_trace *trace = object;
    (void)value;
    trace->numbers[trace->changes] = number;
    trace->channels[trace->changes++] = channel;
}

static void on_print(void *object, int number, int value, int channel)
{
    callback_trace *trace = object;
    (void)number;
    (void)value;
    (void)channel;
    trace->prints++;
}

static void on_raw(void *object, int status, int first, int second)
{
    callback_trace *trace = object;
    (void)status;
    (void)first;
    (void)second;
    trace->raws++;
}

static void test_callbacks_and_timestamp_safety(void)
{
    asig_midi_message events[200] = {{0}};
    events[0].message = 0xB0 | (7 << 8) | (20 << 16);
    events[1].message = 0xB1 | (7 << 8) | (30 << 16);
    events[2].message = 0xB1 | (9 << 8) | (40 << 16);
    events[3].message = 0xF8;
    asig_midi_input input = {events, 4, 200, 0, 0, 1};
    callback_trace first = {0}, second = {0}, raw = {0};
    asig_ctl_scan scan;
    asig_ctl_scan2 scan2;
    asig_raw_midi receiver;
    assert(asig_ctl_scan_init(&scan, 8000, 7, &input, on_change, on_print, &first, 1, NULL) == ASIG_OK);
    assert(asig_ctl_scan2_init(&scan2, 8000, 7, &input, on_change, on_print, &second, 1, NULL) == ASIG_OK);
    assert(asig_raw_midi_init(&receiver, 8000, 7, &input, on_raw, &raw, NULL) == ASIG_OK);
    asig_ctl_scan_process(&scan);
    asig_ctl_scan2_process(&scan2);
    asig_raw_midi_process(&receiver);
    assert(first.changes == 2 && second.changes == 3 && first.prints == 3 && raw.raws == 4);
    assert(first.numbers[0] == 7 && first.numbers[1] == 9);
    assert(second.channels[0] == 1 && second.channels[1] == 2);
    asig_ctl_scan_reset(&scan);
    assert(scan.ctl_number == -1);
    asig_ctl_scan2_reset(&scan2);
    assert(scan2.ctl_number == -1 && scan2.midi_channel == -1);
    asig_ctl_scan_destroy(&scan);
    asig_ctl_scan2_destroy(&scan2);
    asig_raw_midi_destroy(&receiver);
    assert(asig_midi_input_position(&input, LONG_MIN, 8000, 7) == 0);
    assert(asig_midi_input_position(&input, LONG_MAX, 8000, 7) == 6);
    input.sample_offsets = 0;
    input.timestamp_offset = LONG_MAX;
    assert(asig_midi_input_position(&input, LONG_MIN, 8000, 7) == 0);
    input.timestamp_offset = LONG_MIN;
    input.elapsed_samples = ULONG_MAX;
    int position = asig_midi_input_position(&input, LONG_MAX, 8000, 7);
    assert(position >= 0 && position < 7);
    assert(asig_midi_status(asig_midi_pack(-1, -1, -1)) == 255);
    assert(asig_midi_data1(asig_midi_pack(-1, -1, -1)) == 255);
    assert(asig_midi_data2(asig_midi_pack(-1, -1, -1)) == 255);
}

static void test_failures_and_configuration(void)
{
    asig_midi_message events[200] = {{0}};
    asig_midi_input midi = {events, 0, 200, 0, 0, 1};
    asig_sample gates[64] = {0};
    asig_stream gate;
    asig_stream_init(&gate, 64, gates, NULL, NULL);
    const asig_sample times[] = {0, .001, .003};
    const asig_sample targets[] = {0, 1, 0};
    allocation_state state = {0};
    asig_allocator allocator = {&state, allocate, resize, release};
    for (int failure = 0; failure < 4; failure++)
    {
        asig_midictl ctl;
        state.remaining = failure;
        assert(asig_midictl_init(&ctl, 8000, 64, &midi, 7, 0, 1, 0, 0, &allocator) ==
               (failure < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_midictl_destroy(&ctl);
        asig_midictl_destroy(&ctl);
        asig_bendin bend;
        state.remaining = failure;
        assert(asig_bendin_init(&bend, 8000, 64, &midi, 2, 0, 0, &allocator) ==
               (failure < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_bendin_destroy(&bend);
        asig_touchin touch;
        state.remaining = failure;
        assert(asig_touchin_init(&touch, 8000, 64, &midi, 0, 1, 0, 0, &allocator) ==
               (failure < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_touchin_destroy(&touch);
        asig_programin program;
        state.remaining = failure;
        assert(asig_programin_init(&program, 8000, 64, &midi, 0, &allocator) ==
               (failure < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_programin_destroy(&program);
        asig_ctl_scan scan;
        state.remaining = failure;
        assert(asig_ctl_scan_init(&scan, 8000, 64, &midi, NULL, NULL, NULL, 0, &allocator) ==
               (failure < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_ctl_scan_destroy(&scan);
        asig_ctl_scan2 scan2;
        state.remaining = failure;
        assert(asig_ctl_scan2_init(&scan2, 8000, 64, &midi, NULL, NULL, NULL, 0, &allocator) ==
               (failure < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_ctl_scan2_destroy(&scan2);
        asig_raw_midi raw;
        state.remaining = failure;
        assert(asig_raw_midi_init(&raw, 8000, 64, &midi, NULL, NULL, &allocator) ==
               (failure < 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_raw_midi_destroy(&raw);
        asig_midi_note notes;
        state.remaining = failure;
        assert(asig_midi_note_init(&notes, 8000, 64, &midi, 3, 0, 0, 127, 0, &allocator) ==
               (failure < 3 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_midi_note_destroy(&notes);
        asig_midi_adsr adsr;
        state.remaining = failure;
        assert(asig_midi_adsr_init(&adsr, 8000, 64, &gate, .01, .02, .5, .1, &allocator) ==
               (failure < 2 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_midi_adsr_destroy(&adsr);
        asig_midi_del_adsr delayed;
        state.remaining = failure;
        assert(asig_midi_del_adsr_init(&delayed, 8000, 64, &gate, 0, .01, .02, .5, .1, &allocator) ==
               (failure < 2 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_midi_del_adsr_destroy(&delayed);
        asig_midi_linseg line;
        state.remaining = failure;
        assert(asig_midi_linseg_init(&line, 8000, 64, &gate, times, targets, 3, 1, &allocator) ==
               (failure < 3 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_midi_linseg_destroy(&line);
        assert(state.live == 0);
    }

    asig_midi_note notes;
    assert(asig_midi_note_init(&notes, 8000, 64, &midi, 3, 0, 0, 127, 0, NULL) == ASIG_OK);
    asig_notein value;
    state.remaining = 0;
    assert(asig_notein_init(&value, 8000, 64, &notes, 0, 0, &allocator) == ASIG_OUT_OF_MEMORY);
    asig_notein_destroy(&value);
    asig_notein_trig trigger;
    state.remaining = 0;
    assert(asig_notein_trig_init(&trigger, &notes, 0, 0, &allocator) == ASIG_OUT_OF_MEMORY);
    asig_notein_trig_destroy(&trigger);
    assert(asig_notein_init(&value, 8000, 64, &notes, 3, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_notein_destroy(&value);
    assert(asig_midi_note_set_channel(&notes, 17) == ASIG_INVALID_ARGUMENT);
    assert(asig_midi_note_set_holdmode(&notes, 5) == ASIG_INVALID_ARGUMENT);
    for (int i = 0; i < 64; i++)
    {
        assert(asig_midi_note_add_event(&notes, 60, 91) == ASIG_OK);
    }

    assert(notes.event_count == 0);
    asig_midi_note_destroy(&notes);
    assert(asig_midi_note_init(&notes, 8000, 1, &midi, 201, 0, 0, 127, 0, NULL) == ASIG_OK);
    notes.note_buf[600] = 60;
    notes.note_buf[601] = 91;
    asig_midi_note_all_notes_off(&notes, -1);
    assert(notes.note_buf[600] == -1 && notes.trigger_streams[401] == 1);
    asig_midi_note_destroy(&notes);
    asig_midi_linseg line;
    state.remaining = 100;
    assert(asig_midi_linseg_init(&line, 8000, 64, &gate, times, targets, 3, 1, &allocator) == ASIG_OK);
    asig_sample *active = line.storage, *pending = line.pending_storage;
    state.remaining = 0;
    assert(asig_midi_linseg_set_points(&line, times, targets, 3) == ASIG_OUT_OF_MEMORY);
    assert(line.storage == active && line.pending_storage == pending && !line.new_list);
    assert(asig_midi_linseg_set_points(&line, times, targets, 0) == ASIG_INVALID_ARGUMENT);
    asig_midi_linseg_destroy(&line);
    assert(state.live == 0);

    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 8000, 18, 2) == ASIG_OK);
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        asig_midictl ctl;
        asig_bendin bend;
        asig_touchin touch;
        asig_programin program;
        asig_midi_adsr adsr;
        asig_midi_del_adsr delayed;
        assert(asig_midictl_init_from_server(&ctl, &server, &midi, 7, 0, 1, 0, 0, NULL) == ASIG_OK);
        assert(asig_bendin_init_from_server(&bend, &server, &midi, 2, 0, 0, NULL) == ASIG_OK);
        assert(asig_touchin_init_from_server(&touch, &server, &midi, 0, 1, 0, 0, NULL) == ASIG_OK);
        assert(asig_programin_init_from_server(&program, &server, &midi, 0, NULL) == ASIG_OK);
        assert(asig_midi_note_init_from_server(&notes, &server, &midi, 3, 0, 0, 127, 0, NULL) == ASIG_OK);
        assert(asig_notein_init_from_server(&value, &server, &notes, 0, 0, NULL) == ASIG_OK);
        assert(asig_notein_trig_init(&trigger, &notes, 0, 0, NULL) == ASIG_OK);
        assert(asig_midi_adsr_init_from_server(&adsr, &server, &gate, .01, .02, .5, .1, NULL) == ASIG_OK);
        assert(asig_midi_del_adsr_init_from_server(&delayed, &server, &gate, 0, .01, .02, .5, .1, NULL) == ASIG_OK);
        assert(asig_midi_linseg_init_from_server(&line, &server, &gate, times, targets, 3, 1, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        double rate = factor == 2 ? 16000 : 4000;
        int frames = factor == 2 ? 36 : 9;
        assert(ctl.base.sr == rate && ctl.base.bufsize == frames);
        assert(bend.base.sr == rate && touch.base.sr == rate && program.base.sr == rate);
        assert(notes.base.sr == rate && notes.base.bufsize == frames);
        assert(value.base.sr == rate && trigger.output.base.bufsize == frames);
        assert(adsr.base.sr == rate && adsr.base.bufsize == frames);
        assert(delayed.base.sr == rate && delayed.base.bufsize == frames);
        assert(line.base.sr == rate && line.base.bufsize == frames);
        assert(asig_server_add(&server, &notes.base.stream) == ASIG_OK);
        assert(asig_server_add(&server, &value.base.stream) == ASIG_OK);
        asig_stream_start(&notes.base.stream, 0, 0, 0, 0);
        asig_object_play(&value.base);
        float output[36];
        asig_server_process(&server, output, NULL, NULL);
        asig_notein_destroy(&value);
        asig_notein_trig_destroy(&trigger);
        asig_midi_note_destroy(&notes);
        asig_midictl_destroy(&ctl);
        asig_bendin_destroy(&bend);
        asig_touchin_destroy(&touch);
        asig_programin_destroy(&program);
        asig_midi_adsr_destroy(&adsr);
        asig_midi_del_adsr_destroy(&delayed);
        asig_midi_linseg_destroy(&line);
        assert(server.stream_count == 0);
    }

    asig_server_destroy(&server);
}

int main(int argc, char **argv)
{
    /* Run one existing contract independently when selected by its processor unit. */
    if (argc == 2)
    {
        if (strcmp(argv[1], "ctl_scan") == 0)
        {
            test_callbacks_and_timestamp_safety();

            return 0;
        }

        if (strcmp(argv[1], "ctl_scan2") == 0)
        {
            test_callbacks_and_timestamp_safety();

            return 0;
        }

        if (strcmp(argv[1], "raw_midi") == 0)
        {
            test_callbacks_and_timestamp_safety();

            return 0;
        }

        return 1;
    }

    const int frames[] = {1, 7, 64};
    test_callbacks_and_timestamp_safety();
    test_failures_and_configuration();

    return 0;
}
