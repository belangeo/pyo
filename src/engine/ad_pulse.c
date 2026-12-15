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

#include "ad_pulse.h"
#include "pulse_backend.h"

static void pyo_pulse_render(void *context, const asig_sample *input, float *output)
{
    Server *self = context;
    if (self->duplex && input)
    {
        memcpy(self->input_buffer, input, (size_t)self->dsp.buffer_size * self->ichnls * sizeof(*input));
    }

    pyoGetMidiEvents(self);
    Server_process_buffers(self);
    memcpy(output, self->output_buffer, (size_t)self->dsp.buffer_size * self->nchnls * sizeof(*output));
    self->midi_count = 0;
}

static int pyo_pulse_shutdown_pending(void *context)
{
    Server *self = context;
    if (self->audio_be_type == PyoPulseAudio && self->audio_be_data &&
        !asig_pulse_is_usable(self->audio_be_data) && self->server_booted)
    {
        PyObject *result = Server_shutdown(self);
        Py_XDECREF(result);
        Server_warning(self, "PulseAudio connection failed. Pyo Server shut down.\n");
    }

    Py_DECREF(self);

    return 0;
}

static void pyo_pulse_unavailable(void *context)
{
    Server *self = context;
    PyGILState_STATE gil = PyGILState_Ensure();
    Py_INCREF(self);
    if (Py_AddPendingCall(pyo_pulse_shutdown_pending, self) != 0)
    {
        Py_DECREF(self);
    }

    PyGILState_Release(gil);
}

int Server_pulse_init(Server *self)
{
    asig_pulse_config config = {0};
    asig_status status;
    asig_pulse *backend = PyMem_RawCalloc(1, sizeof(*backend));
    if (!backend)
    {
        return -1;
    }

    self->audio_be_data = backend;
    config.client_name = "pyo";
    config.input_channels = self->duplex ? self->ichnls : 0;
    config.input_offset = self->input_offset;
    config.output_offset = self->output_offset;
    config.hooks.context = self;
    config.hooks.render = pyo_pulse_render;
    config.hooks.unavailable = pyo_pulse_unavailable;
    Py_BEGIN_ALLOW_THREADS
    status = asig_server_configure(&self->dsp, self->dsp.sampling_rate, self->dsp.buffer_size, self->nchnls);
    if (status == ASIG_OK)
    {
        status = asig_pulse_open(backend, &self->dsp, &config);
    }

    Py_END_ALLOW_THREADS

    if (status != ASIG_OK)
    {
        Server_error(self, "Cannot open PulseAudio backend (status %d).\n", status);
    }

    return status == ASIG_OK ? 0 : -1;
}

int Server_pulse_deinit(Server *self)
{
    asig_pulse *backend = self->audio_be_data;
    asig_status status;
    Py_BEGIN_ALLOW_THREADS
    status = asig_pulse_close(backend);
    Py_END_ALLOW_THREADS

    if (status == ASIG_OK)
    {
        PyMem_RawFree(backend);
        self->audio_be_data = NULL;
    }

    return status == ASIG_OK ? 0 : -1;
}

int Server_pulse_start(Server *self)
{
    asig_status status;
    Py_BEGIN_ALLOW_THREADS
    status = asig_pulse_activate(self->audio_be_data);
    Py_END_ALLOW_THREADS

    return status == ASIG_OK ? 0 : -1;
}

int Server_pulse_stop(Server *self)
{
    asig_status status;
    Py_BEGIN_ALLOW_THREADS
    status = asig_pulse_deactivate(self->audio_be_data);
    Py_END_ALLOW_THREADS

    return status == ASIG_OK ? 0 : -1;
}
