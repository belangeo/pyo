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

/* Enable POSIX thread/sleep declarations in the private platform helpers. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif // _WIN32

#include "portmidi_backend.h"
#include "backend_thread.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <porttime.h>

/* Protect process-wide PortMidi and PortTime ownership. */
static asig_backend_mutex portmidi_mutex = ASIG_BACKEND_MUTEX_INITIALIZER;
/* Active query/backend initialization leases. */
static unsigned int portmidi_references;
/* Whether this instance started the timer and must stop it on final release. */
static int portmidi_owns_timer;
/* Current worker identity, without racing its creation/join bookkeeping. */
static ASIG_BACKEND_THREAD_LOCAL asig_portmidi *portmidi_polling;

/* Device handles and independently controlled polling state. */
struct asig_portmidi_state
{
    PmStream *inputs[ASIG_PORTMIDI_DEVICE_CAPACITY];
    PmStream *outputs[ASIG_PORTMIDI_DEVICE_CAPACITY];
    int input_ids[ASIG_PORTMIDI_DEVICE_CAPACITY];
    int output_ids[ASIG_PORTMIDI_DEVICE_CAPACITY];
    size_t input_count;
    size_t output_count;
    asig_backend_mutex mutex;
    asig_backend_thread worker;
    int worker_started;
    asig_backend_atomic running;
    asig_portmidi_receive_fn receive;
    void *context;
};

asig_status asig_portmidi_acquire(void)
{
    asig_status result = ASIG_OK;
    asig_backend_lock(&portmidi_mutex);
    if (portmidi_references == UINT_MAX)
    {
        result = ASIG_OUT_OF_MEMORY;
    }
    else if (portmidi_references == 0)
    {
        if (Pm_Initialize() != pmNoError)
        {
            result = ASIG_IO_ERROR;
        }
        else
        {
            portmidi_owns_timer = !Pt_Started();
            if (portmidi_owns_timer && Pt_Start(1, NULL, NULL) != ptNoError)
            {
                Pm_Terminate();
                portmidi_owns_timer = 0;
                result = ASIG_IO_ERROR;
            }
        }
    }

    if (result == ASIG_OK)
    {
        portmidi_references++;
    }

    asig_backend_unlock(&portmidi_mutex);

    return result;
}

asig_status asig_portmidi_release(void)
{
    asig_status result = ASIG_OK;
    asig_backend_lock(&portmidi_mutex);
    if (!portmidi_references)
    {
        result = ASIG_INVALID_ARGUMENT;
    }
    else if (--portmidi_references == 0)
    {
        if (portmidi_owns_timer && Pt_Stop() != ptNoError)
        {
            result = ASIG_IO_ERROR;
        }

        portmidi_owns_timer = 0;
        if (Pm_Terminate() != pmNoError)
        {
            result = ASIG_IO_ERROR;
        }
    }

    asig_backend_unlock(&portmidi_mutex);

    return result;
}

int asig_portmidi_device_count(void)
{
    return Pm_CountDevices();
}

int asig_portmidi_default_input(void)
{
    return Pm_GetDefaultInputDeviceID();
}

int asig_portmidi_default_output(void)
{
    return Pm_GetDefaultOutputDeviceID();
}

const PmDeviceInfo *asig_portmidi_device_info(int device)
{
    return Pm_GetDeviceInfo(device);
}

const char *asig_portmidi_error_text(PmError error)
{
    return Pm_GetErrorText(error);
}

int32_t asig_portmidi_time(void)
{
    return Pt_Started() ? Pt_Time() : 0;
}

static int asig_portmidi_selected(const int *devices, size_t count, int device, int total, int output)
{
    if (count == 1)
    {
        int selected = devices[0];
        if (selected == -1)
        {
            selected = output ? Pm_GetDefaultOutputDeviceID() : Pm_GetDefaultInputDeviceID();
        }

        return selected >= total || selected == device;
    }

    for (size_t index = 0; index < count; index++)
    {
        if (devices[index] == device)
        {
            return 1;
        }
    }

    return 0;
}

asig_status asig_portmidi_open(asig_portmidi *self, const asig_portmidi_config *config)
{
    asig_status result;
    if (!self || self->state || !config || (config->input_count && !config->input_devices) ||
        (config->output_count && !config->output_devices) || (!config->input_count && !config->output_count))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    result = asig_portmidi_acquire();
    if (result != ASIG_OK)
    {
        return result;
    }

    asig_portmidi_state *state = calloc(1, sizeof(*state));
    if (!state)
    {
        asig_portmidi_release();

        return ASIG_OUT_OF_MEMORY;
    }

    self->state = state;
    state->receive = config->receive;
    state->context = config->context;
    asig_backend_atomic_init(&state->running, 0);
    if (!asig_backend_mutex_init(&state->mutex))
    {
        free(state);
        self->state = NULL;
        asig_portmidi_release();

        return ASIG_IO_ERROR;
    }

    int total = Pm_CountDevices();
    for (int device = 0; device < total; device++)
    {
        const PmDeviceInfo *info = Pm_GetDeviceInfo(device);
        if (!info)
        {
            continue;
        }

        if (info->input && state->input_count < ASIG_PORTMIDI_DEVICE_CAPACITY &&
            asig_portmidi_selected(config->input_devices, config->input_count, device, total, 0))
        {
            PmStream *stream = NULL;
            if (Pm_OpenInput(&stream, device, NULL, 100, NULL, NULL) == pmNoError)
            {
                if (Pm_SetFilter(stream, config->input_filter) == pmNoError)
                {
                    state->input_ids[state->input_count] = device;
                    state->inputs[state->input_count++] = stream;
                }
                else
                {
                    Pm_Close(stream);
                }
            }
            else if (stream)
            {
                Pm_Close(stream);
            }
        }

        if (info->output && state->output_count < ASIG_PORTMIDI_DEVICE_CAPACITY &&
            asig_portmidi_selected(config->output_devices, config->output_count, device, total, 1))
        {
            if (!config->allow_ms_mapper && (strcmp(info->name, "Microsoft MIDI Mapper") == 0 ||
                strcmp(info->name, "Microsoft GS Wavetable Synth") == 0))
            {
                continue;
            }

            PmStream *stream = NULL;
            if (Pm_OpenOutput(&stream, device, NULL, 100, NULL, NULL, 1) == pmNoError)
            {
                state->output_ids[state->output_count] = device;
                state->outputs[state->output_count++] = stream;
            }
            else if (stream)
            {
                Pm_Close(stream);
            }
        }
    }

    if (!state->input_count && !state->output_count)
    {
        asig_portmidi_close(self);

        return ASIG_IO_ERROR;
    }

    return ASIG_OK;
}

size_t asig_portmidi_count(const asig_portmidi *self, int output)
{
    return self && self->state ? (output ? self->state->output_count : self->state->input_count) : 0;
}

int asig_portmidi_device(const asig_portmidi *self, int output, size_t index)
{
    if (index >= asig_portmidi_count(self, output))
    {
        return -1;
    }

    return output ? self->state->output_ids[index] : self->state->input_ids[index];
}

static asig_status asig_portmidi_read_locked(
    asig_portmidi *self,
    asig_midi_event *events,
    size_t capacity,
    size_t *count
)
{
    asig_status result = ASIG_OK;
    asig_portmidi_state *state = self->state;
    *count = 0;
    asig_backend_lock(&state->mutex);
    for (size_t index = 0; index < state->input_count && *count < capacity; index++)
    {
        while (*count < capacity)
        {
            PmEvent event;
            int read = Pm_Read(state->inputs[index], &event, 1);
            if (read <= 0)
            {
                if (read < 0)
                {
                    result = ASIG_IO_ERROR;
                }

                break;
            }

            events[*count].message = event.message;
            events[*count].timestamp = event.timestamp;
            events[(*count)++].device = state->input_ids[index];
        }
    }

    asig_backend_unlock(&state->mutex);

    return result;
}

asig_status asig_portmidi_read(asig_portmidi *self, asig_midi_event *events, size_t capacity, size_t *count)
{
    if (count)
    {
        *count = 0;
    }

    if (!self || !self->state || !count || (capacity && !events) || self->state->worker_started)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    return asig_portmidi_read_locked(self, events, capacity, count);
}

static asig_status asig_portmidi_write(asig_portmidi *self, int device, PmEvent *events, int count)
{
    asig_portmidi_state *state = self->state;
    asig_status result = ASIG_OK;
    int matched = 0;
    asig_backend_lock(&state->mutex);
    for (size_t index = 0; index < state->output_count; index++)
    {
        if (device == -1 || device == state->output_ids[index])
        {
            matched = 1;
            if (Pm_Write(state->outputs[index], events, count) != pmNoError)
            {
                result = ASIG_IO_ERROR;
            }
        }
    }

    asig_backend_unlock(&state->mutex);

    return matched ? result : ASIG_INVALID_ARGUMENT;
}

asig_status asig_portmidi_send(asig_portmidi *self, int device, int32_t message, int32_t delay_ms)
{
    if (!self || !self->state)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    PmEvent event = {message, (int32_t)((uint32_t)asig_portmidi_time() + (uint32_t)delay_ms)};

    return asig_portmidi_write(self, device, &event, 1);
}

asig_status asig_portmidi_note(asig_portmidi *self, int pitch, int velocity, int channel, int32_t duration_ms)
{
    if (!self || !self->state || pitch < 0 || pitch > 127 || velocity < 0 || velocity > 127 ||
        channel < 0 || channel > 16 || duration_ms < 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int status = 0x90 | (channel ? channel - 1 : 0);
    int32_t now = asig_portmidi_time();
    PmEvent events[2] = {
        {Pm_Message(status, pitch, velocity), now},
        {Pm_Message(status, pitch, 0), (int32_t)((uint32_t)now + (uint32_t)duration_ms)}
    };

    return asig_portmidi_write(self, -1, events, 2);
}

asig_status asig_portmidi_send_sysex(
    asig_portmidi *self,
    int device,
    const unsigned char *message,
    size_t size,
    int32_t delay_ms
)
{
    if (!self || !self->state || !message || size < 2 || message[0] != 0xF0 || message[size - 1] != 0xF7)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_portmidi_state *state = self->state;
    int32_t timestamp = (int32_t)((uint32_t)asig_portmidi_time() + (uint32_t)delay_ms);
    asig_status result = ASIG_OK;
    int matched = 0;
    asig_backend_lock(&state->mutex);
    for (size_t index = 0; index < state->output_count; index++)
    {
        if (device == -1 || device == state->output_ids[index])
        {
            matched = 1;
            if (Pm_WriteSysEx(state->outputs[index], timestamp, (unsigned char *)message) != pmNoError)
            {
                result = ASIG_IO_ERROR;
            }
        }
    }

    asig_backend_unlock(&state->mutex);

    return matched ? result : ASIG_INVALID_ARGUMENT;
}

static ASIG_BACKEND_THREAD_RETURN asig_portmidi_poll_worker(void *object)
{
    asig_portmidi *self = object;
    asig_portmidi_state *state = self->state;
    asig_midi_event events[64];
    asig_backend_lock(&state->mutex);
    asig_backend_unlock(&state->mutex);
    portmidi_polling = self;
    while (asig_backend_atomic_load(&state->running))
    {
        size_t count;
        asig_portmidi_read_locked(self, events, 64, &count);
        for (size_t index = 0; index < count && asig_backend_atomic_load(&state->running); index++)
        {
            state->receive(state->context, &events[index]);
        }

        asig_backend_sleep();
    }

    portmidi_polling = NULL;

    return ASIG_BACKEND_THREAD_RESULT;
}

int asig_portmidi_is_poll_thread(const asig_portmidi *self)
{
    return self && portmidi_polling == self;
}

asig_status asig_portmidi_start_polling(asig_portmidi *self)
{
    if (!self || !self->state || !self->state->input_count || !self->state->receive ||
        asig_portmidi_is_poll_thread(self))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_portmidi_state *state = self->state;
    if (state->worker_started)
    {
        asig_portmidi_stop_polling(self);
    }

    asig_backend_lock(&state->mutex);
    asig_backend_atomic_store(&state->running, 1);
    if (!asig_backend_thread_start(&state->worker, asig_portmidi_poll_worker, self))
    {
        asig_backend_atomic_store(&state->running, 0);
        asig_backend_unlock(&state->mutex);

        return ASIG_IO_ERROR;
    }

    state->worker_started = 1;
    asig_backend_unlock(&state->mutex);

    return ASIG_OK;
}

void asig_portmidi_stop_polling(asig_portmidi *self)
{
    if (!self || !self->state)
    {
        return;
    }

    asig_portmidi_state *state = self->state;
    asig_backend_atomic_store(&state->running, 0);
    if (state->worker_started && !asig_portmidi_is_poll_thread(self))
    {
        asig_backend_thread_join(state->worker);
        state->worker_started = 0;
    }
}

asig_status asig_portmidi_close(asig_portmidi *self)
{
    asig_status result = ASIG_OK;
    if (!self || !self->state)
    {
        return ASIG_OK;
    }

    if (asig_portmidi_is_poll_thread(self))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_portmidi_stop_polling(self);
    asig_portmidi_state *state = self->state;
    for (size_t index = 0; index < state->input_count; index++)
    {
        if (Pm_Close(state->inputs[index]) != pmNoError)
        {
            result = ASIG_IO_ERROR;
        }
    }

    for (size_t index = 0; index < state->output_count; index++)
    {
        if (Pm_Close(state->outputs[index]) != pmNoError)
        {
            result = ASIG_IO_ERROR;
        }
    }

    asig_backend_mutex_destroy(&state->mutex);
    free(state);
    self->state = NULL;
    if (asig_portmidi_release() != ASIG_OK)
    {
        result = ASIG_IO_ERROR;
    }

    return result;
}
