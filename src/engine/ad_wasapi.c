/* SPDX-License-Identifier: ISC
 * Copyright (c) 2026 Olivier Belanger
 * Permission to use, copy, modify, and/or distribute this software for any purpose with or without fee is
 * hereby granted, provided that the above copyright notice and this permission notice appear in all copies.
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES WITH REGARD TO THIS SOFTWARE
 * INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE
 * FOR ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS
 * OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING
 * OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#include "ad_wasapi.h"
#include "wasapi_backend.h"

#include <string.h>

static void pyo_wasapi_render(void *context, const asig_sample *input, float *output)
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

static int pyo_wasapi_shutdown_pending(void *context)
{
    Server *self = context;
    if (self->audio_be_type == PyoWasapi && self->audio_be_data &&
        !asig_wasapi_is_usable(self->audio_be_data) && self->server_booted)
    {
        PyObject *result = Server_shutdown(self);
        Py_XDECREF(result);
        Server_warning(self, "WASAPI device became unavailable. Pyo Server shut down.\n");
    }

    Py_DECREF(self);

    return 0;
}

static void pyo_wasapi_unavailable(void *context)
{
    Server *self = context;
    PyGILState_STATE gil = PyGILState_Ensure();
    Py_INCREF(self);
    if (Py_AddPendingCall(pyo_wasapi_shutdown_pending, self) != 0)
    {
        Py_DECREF(self);
    }

    PyGILState_Release(gil);
}

int Server_wasapi_init(Server *self)
{
    asig_wasapi *backend = PyMem_RawCalloc(1, sizeof(*backend));
    if (!backend)
    {
        return -1;
    }

    asig_wasapi_config config = {0};
    self->audio_be_data = backend;
    config.mode = self->wasapi_exclusive ? ASIG_WASAPI_EXCLUSIVE : ASIG_WASAPI_SHARED;
    config.period_frames = self->wasapi_period;
    config.input_channels = self->duplex ? self->ichnls : 0;
    config.input_offset = self->input_offset;
    config.output_offset = self->output_offset;
    config.hooks.context = self;
    config.hooks.render = pyo_wasapi_render;
    config.hooks.unavailable = pyo_wasapi_unavailable;
    if (self->wasapi_input_device)
    {
        config.input_device = PyUnicode_AsUTF8(self->wasapi_input_device);
        if (!config.input_device)
        {
            return -1;
        }
    }

    if (self->wasapi_output_device)
    {
        config.output_device = PyUnicode_AsUTF8(self->wasapi_output_device);
        if (!config.output_device)
        {
            return -1;
        }
    }

    asig_status status;
    Py_BEGIN_ALLOW_THREADS
    status = asig_server_configure(&self->dsp, self->dsp.sampling_rate, self->dsp.buffer_size, self->nchnls);
    if (status == ASIG_OK)
    {
        status = asig_wasapi_open(backend, &self->dsp, &config);
    }

    Py_END_ALLOW_THREADS

    if (status != ASIG_OK)
    {
        Server_error(
            self,
            "Cannot open WASAPI %s backend (status %d).\n",
            self->wasapi_exclusive ? "exclusive" : "shared",
            status
        );
    }

    return status == ASIG_OK ? 0 : -1;
}

int Server_wasapi_deinit(Server *self)
{
    asig_wasapi *backend = self->audio_be_data;
    asig_status status;
    Py_BEGIN_ALLOW_THREADS
    status = asig_wasapi_close(backend);
    Py_END_ALLOW_THREADS

    if (status == ASIG_OK)
    {
        PyMem_RawFree(backend);
        self->audio_be_data = NULL;
    }

    return status == ASIG_OK ? 0 : -1;
}

int Server_wasapi_start(Server *self)
{
    asig_status status;
    Py_BEGIN_ALLOW_THREADS
    status = asig_wasapi_activate(self->audio_be_data);
    Py_END_ALLOW_THREADS

    return status == ASIG_OK ? 0 : -1;
}

int Server_wasapi_stop(Server *self)
{
    asig_status status;
    Py_BEGIN_ALLOW_THREADS
    status = asig_wasapi_deactivate(self->audio_be_data);
    Py_END_ALLOW_THREADS

    return status == ASIG_OK ? 0 : -1;
}

int Server_wasapi_in_callback(Server *self)
{
    return asig_wasapi_is_callback_thread(self->audio_be_data);
}

PyObject *Server_getWasapiInfo(Server *self, PyObject *unused)
{
    (void)unused;
    asig_wasapi_info info;
    if (self->audio_be_type != PyoWasapi || asig_wasapi_get_info(self->audio_be_data, &info) != ASIG_OK)
    {
        PyErr_SetString(PyExc_RuntimeError, "Boot a WASAPI server before requesting its stream information.");

        return NULL;
    }

    return Py_BuildValue(
        "{s:s,s:I,s:I,s:I,s:i,s:i,s:O,s:O,s:i}",
        "mode",
        info.mode == ASIG_WASAPI_SHARED ? "shared" : "exclusive",
        "sample_rate",
        info.sample_rate,
        "period_frames",
        info.period_frames,
        "buffer_frames",
        info.buffer_frames,
        "bits_per_sample",
        info.bits_per_sample,
        "valid_bits",
        info.valid_bits,
        "floating_point",
        info.floating_point ? Py_True : Py_False,
        "low_latency_shared",
        info.low_latency_shared ? Py_True : Py_False,
        "error",
        info.error
    );
}

static int collect_device(void *object, const char *id, const char *name, int is_default)
{
    PyObject *devices = object;
    PyObject *device = Py_BuildValue(
        "{s:s,s:s,s:O}",
        "id",
        id,
        "name",
        name,
        "default",
        is_default ? Py_True : Py_False
    );
    if (!device)
    {
        return 0;
    }

    int result = PyList_Append(devices, device);
    Py_DECREF(device);

    return result == 0;
}

PyObject *pyo_wasapi_devices(PyObject *module, PyObject *unused)
{
    (void)module;
    (void)unused;
    PyObject *input = PyList_New(0);
    PyObject *output = PyList_New(0);
    if (!input || !output)
    {
        Py_XDECREF(input);
        Py_XDECREF(output);

        return NULL;
    }

    asig_status status = asig_wasapi_enumerate(0, collect_device, output);
    if (status == ASIG_OK && !PyErr_Occurred())
    {
        status = asig_wasapi_enumerate(1, collect_device, input);
    }

    if (status != ASIG_OK || PyErr_Occurred())
    {
        Py_DECREF(input);
        Py_DECREF(output);
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_OSError, "Cannot enumerate Windows audio endpoints.");
        }

        return NULL;
    }

    return Py_BuildValue("{s:N,s:N}", "input", input, "output", output);
}
