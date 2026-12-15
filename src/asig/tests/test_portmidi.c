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

/* Deterministic MIDI device simulation, including worker callbacks and partial/error cleanup. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif // _WIN32

#include "portmidi_backend.h"
#include "backend_thread.h"

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <porttime.h>

/* Simulated MIDI handle; access is synchronized by the native backend during polling. */
typedef struct
{
    int device;
    int output;
    int remaining;
} fake_midi_stream;

/* Simulated device metadata, initialized explicitly for compatibility across PortMidi versions. */
static PmDeviceInfo devices[4];
/* Simulated lifecycle counters and injected errors; mutated only while polling is stopped. */
static int initialized, timer, handles, init_calls, terminate_calls, fail_init, fail_timer, fail_input, fail_read;
/* Number and content of writes emitted by the backend. */
static int write_count, sysex_count;
/* Last scheduled events; used to verify common-origin note deadlines. */
static PmEvent written[2];

/* Vendor entry points called by the separately compiled backend; keep their external linkage. */
PmError Pm_Initialize(void)
{
    if (fail_init)
    {
        return pmHostError;
    }

    initialized = 1;
    init_calls++;

    return pmNoError;
}

PmError Pm_Terminate(void)
{
    assert(handles == 0);
    initialized = 0;
    terminate_calls++;

    return pmNoError;
}

PtError Pt_Start(int resolution, PtCallback *callback, void *context)
{
    (void)resolution;
    (void)callback;
    (void)context;
    if (fail_timer)
    {
        return ptHostError;
    }

    timer = 1;

    return ptNoError;
}

PtError Pt_Stop(void)
{
    timer = 0;

    return ptNoError;
}

int Pt_Started(void)
{
    return timer;
}

PtTimestamp Pt_Time(void)
{
    return 1000;
}

int Pm_CountDevices(void)
{
    return initialized ? 4 : 0;
}

PmDeviceID Pm_GetDefaultInputDeviceID(void)
{
    return 0;
}

PmDeviceID Pm_GetDefaultOutputDeviceID(void)
{
    return 1;
}

const PmDeviceInfo *Pm_GetDeviceInfo(PmDeviceID device)
{
    return device >= 0 && device < 4 ? &devices[device] : NULL;
}

const char *Pm_GetErrorText(PmError error)
{
    (void)error;

    return "simulated MIDI failure";
}

PmError Pm_OpenInput(
    PortMidiStream **stream,
    PmDeviceID device,
    void *driver,
    int32_t capacity,
    PmTimeProcPtr clock,
    void *context
)
{
    (void)driver;
    (void)capacity;
    (void)clock;
    (void)context;
    if (fail_input)
    {
        return pmHostError;
    }

    fake_midi_stream *result = calloc(1, sizeof(*result));
    assert(result && timer);
    result->device = device;
    result->remaining = 2;
    *stream = (PortMidiStream *)result;
    handles++;

    return pmNoError;
}

PmError Pm_OpenOutput(
    PortMidiStream **stream,
    PmDeviceID device,
    void *driver,
    int32_t capacity,
    PmTimeProcPtr clock,
    void *context,
    int32_t latency
)
{
    assert(latency == 1);
    int injected = fail_input;
    fail_input = 0;
    PmError result = Pm_OpenInput(stream, device, driver, capacity, clock, context);
    fail_input = injected;
    if (result == pmNoError)
    {
        ((fake_midi_stream *)*stream)->output = 1;
    }

    return result;
}

PmError Pm_SetFilter(PortMidiStream *stream, int32_t filters)
{
    (void)stream;
    assert(filters == (PM_FILT_ACTIVE | PM_FILT_CLOCK));

    return pmNoError;
}

PmError Pm_Close(PortMidiStream *stream)
{
    assert(stream && handles > 0);
    free(stream);
    handles--;

    return pmNoError;
}

int Pm_Read(PortMidiStream *stream, PmEvent *buffer, int32_t capacity)
{
    fake_midi_stream *state = (fake_midi_stream *)stream;
    assert(capacity == 1 && !state->output);
    if (fail_read)
    {
        return pmBufferOverflow;
    }

    if (!state->remaining)
    {
        return 0;
    }

    buffer->message = Pm_Message(0x90, state->device + 60, state->remaining--);
    buffer->timestamp = 999;

    return 1;
}

PmError Pm_Write(PortMidiStream *stream, PmEvent *events, int32_t count)
{
    assert(((fake_midi_stream *)stream)->output && count <= 2);
    memcpy(written, events, (size_t)count * sizeof(*events));
    write_count++;

    return pmNoError;
}

PmError Pm_WriteSysEx(PortMidiStream *stream, PmTimestamp timestamp, unsigned char *message)
{
    assert(((fake_midi_stream *)stream)->output && timestamp == 1012);
    assert(message[0] == 0xF0 && message[2] == 0xF7);
    sysex_count++;

    return pmNoError;
}

/* Atomic callback observation, independent of simulated vendor storage. */
static asig_backend_atomic received;

static void receive(void *context, const asig_midi_event *event)
{
    asig_portmidi *self = context;
    assert(asig_portmidi_is_poll_thread(self));
    assert(event->device == 0 && event->timestamp == 999);
    assert(asig_portmidi_close(self) == ASIG_INVALID_ARGUMENT);
    asig_backend_atomic_store(&received, 1);
    asig_portmidi_stop_polling(self);
}

int main(void)
{
    asig_portmidi backend = {0};
    asig_portmidi_config config = {0};
    int all = 999;
    int default_input = -1;
    asig_midi_event events[8];
    size_t count;
    for (int index = 0; index < 4; index++)
    {
        devices[index].structVersion = 1;
        devices[index].name = index == 3 ? "Microsoft MIDI Mapper" : "test port";
        devices[index].interf = "simulated";
        devices[index].input = index == 0 || index == 2;
        devices[index].output = index == 1 || index == 2 || index == 3;
    }

    config.input_devices = config.output_devices = &all;
    config.input_count = config.output_count = 1;
    config.input_filter = PM_FILT_ACTIVE | PM_FILT_CLOCK;
    assert(asig_portmidi_close(NULL) == ASIG_OK);
    assert(asig_portmidi_release() == ASIG_INVALID_ARGUMENT);
    fail_init = 1;
    assert(asig_portmidi_open(&backend, &config) == ASIG_IO_ERROR);
    fail_init = 0;
    fail_timer = 1;
    assert(asig_portmidi_open(&backend, &config) == ASIG_IO_ERROR);
    assert(!initialized && !timer && !handles);
    fail_timer = 0;
    assert(asig_portmidi_open(&backend, &config) == ASIG_OK);
    assert(asig_portmidi_count(&backend, 0) == 2 && asig_portmidi_count(&backend, 1) == 2);
    int before = init_calls;
    int terminations = terminate_calls;
    assert(asig_portmidi_acquire() == ASIG_OK);
    assert(asig_portmidi_release() == ASIG_OK);
    assert(init_calls == before && terminate_calls == terminations && timer);
    assert(asig_portmidi_read(&backend, events, 1, &count) == ASIG_OK && count == 1);
    assert(events[0].device == 0 && events[0].timestamp == 999);
    assert(asig_portmidi_read(&backend, events, 8, &count) == ASIG_OK && count == 3);
    fail_read = 1;
    assert(asig_portmidi_read(&backend, events, 8, &count) == ASIG_IO_ERROR && count == 0);
    fail_read = 0;
    assert(asig_portmidi_send(&backend, -1, Pm_Message(0xB0, 7, 100), 12) == ASIG_OK);
    assert(write_count == 2 && written[0].timestamp == 1012);
    assert(asig_portmidi_send(&backend, 1, Pm_Message(0xC0, 8, 0), -5) == ASIG_OK);
    assert(write_count == 3 && written[0].timestamp == 995);
    assert(asig_portmidi_send(&backend, 123, 0, 0) == ASIG_INVALID_ARGUMENT);
    assert(asig_portmidi_note(&backend, 60, 100, 2, 200) == ASIG_OK);
    assert(written[0].timestamp == 1000 && written[1].timestamp == 1200);
    assert(Pm_MessageStatus(written[0].message) == 0x91 && Pm_MessageData2(written[1].message) == 0);
    unsigned char sysex[3] = {0xF0, 1, 0xF7};
    assert(asig_portmidi_send_sysex(&backend, -1, sysex, 3, 12) == ASIG_OK && sysex_count == 2);
    assert(asig_portmidi_send_sysex(&backend, -1, sysex, 2, 12) == ASIG_INVALID_ARGUMENT);
    assert(asig_portmidi_close(&backend) == ASIG_OK);
    assert(!handles && !initialized && !timer);
    assert(asig_portmidi_close(&backend) == ASIG_OK);

    /* One failed direction must not terminate the other successfully opened direction. */
    fail_input = 1;
    assert(asig_portmidi_open(&backend, &config) == ASIG_OK);
    assert(asig_portmidi_count(&backend, 0) == 0 && asig_portmidi_count(&backend, 1) == 2);
    assert(asig_portmidi_close(&backend) == ASIG_OK);
    config.output_count = 0;
    assert(asig_portmidi_open(&backend, &config) == ASIG_IO_ERROR);
    assert(!backend.state && !initialized && !timer && !handles);
    fail_input = 0;
    config.input_devices = &default_input;
    config.receive = receive;
    config.context = &backend;
    asig_backend_atomic_init(&received, 0);
    assert(asig_portmidi_open(&backend, &config) == ASIG_OK);
    assert(asig_portmidi_start_polling(&backend) == ASIG_OK);
    for (int attempt = 0; attempt < 1000 && !asig_backend_atomic_load(&received); attempt++)
    {
        asig_backend_sleep();
    }

    asig_portmidi_stop_polling(&backend);
    assert(asig_backend_atomic_load(&received) == 1);
    assert(asig_portmidi_close(&backend) == ASIG_OK);
    assert(!handles && !initialized && !timer);

    return 0;
}
