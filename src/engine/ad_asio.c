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

#include "ad_asio.h"
#include "asio_backend.h"

#include <string.h>

static void pyo_asio_render(void *context, const asig_sample *input, float *output)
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

int Server_asio_init(Server *self)
{
    asig_asio *backend = PyMem_RawCalloc(1, sizeof(*backend));
    if (!backend)
    {
        return -1;
    }

    self->audio_be_data = backend;
    asig_asio_config config = {0};
    config.input_channels = self->duplex ? self->ichnls : 0;
    config.input_offset = self->input_offset;
    config.output_offset = self->output_offset;
    config.render = pyo_asio_render;
    config.context = self;
    config.driver = self->asio_driver ? PyUnicode_AsUTF8(self->asio_driver) : NULL;
    int *inputs = Server_asio_selectors(self->asio_input_channels, config.input_channels);
    int *outputs = Server_asio_selectors(self->asio_output_channels, self->nchnls);
    if (PyErr_Occurred())
    {
        PyMem_RawFree(inputs);
        PyMem_RawFree(outputs);

        return -1;
    }

    config.input_selectors = inputs;
    config.output_selectors = outputs;
    asig_status status;
    Py_BEGIN_ALLOW_THREADS
    status = asig_server_configure(&self->dsp, self->dsp.sampling_rate, self->dsp.buffer_size, self->nchnls);
    if (status == ASIG_OK)
    {
        status = asig_asio_open(backend, &self->dsp, &config);
    }

    Py_END_ALLOW_THREADS
    PyMem_RawFree(inputs);
    PyMem_RawFree(outputs);
    if (status != ASIG_OK)
    {
        Server_error(self, "Cannot open native ASIO (status %d, driver error %ld).\n", status, backend->error);
    }

    return status == ASIG_OK ? 0 : -1;
}

int Server_asio_deinit(Server *self)
{
    asig_asio *backend = self->audio_be_data;
    asig_status status;
    Py_BEGIN_ALLOW_THREADS
    status = asig_asio_close(backend);
    Py_END_ALLOW_THREADS
    if (status == ASIG_OK)
    {
        PyMem_RawFree(backend);
        self->audio_be_data = NULL;
    }

    return status == ASIG_OK ? 0 : -1;
}

int Server_asio_start(Server *self)
{
    asig_status status;
    Py_BEGIN_ALLOW_THREADS
    status = asig_asio_activate(self->audio_be_data);
    Py_END_ALLOW_THREADS

    return status == ASIG_OK ? 0 : -1;
}

int Server_asio_stop(Server *self)
{
    asig_status status;
    Py_BEGIN_ALLOW_THREADS
    status = asig_asio_deactivate(self->audio_be_data);
    Py_END_ALLOW_THREADS

    return status == ASIG_OK ? 0 : -1;
}

int Server_asio_in_callback(Server *self)
{
    return asig_asio_is_callback_thread(self->audio_be_data);
}

PyObject *Server_getAsioInfo(Server *self, PyObject *unused)
{
    (void)unused;
    asig_asio_info info;
    if (self->audio_be_type != PyoAsio || asig_asio_get_info(self->audio_be_data, &info) != ASIG_OK)
    {
        PyErr_SetString(PyExc_RuntimeError, "Boot a native ASIO server before requesting stream information.");

        return NULL;
    }

    return Py_BuildValue(
        "{s:l,s:l,s:l,s:l,s:l,s:l,s:l,s:l,s:l,s:d,s:l,s:O}",
        "minimum_frames",
        info.minimum_frames,
        "maximum_frames",
        info.maximum_frames,
        "preferred_frames",
        info.preferred_frames,
        "granularity",
        info.granularity,
        "buffer_frames",
        info.buffer_frames,
        "input_latency",
        info.input_latency,
        "output_latency",
        info.output_latency,
        "input_channels",
        info.input_channels,
        "output_channels",
        info.output_channels,
        "sample_rate",
        info.sample_rate,
        "error",
        info.error,
        "usable",
        asig_asio_is_usable(self->audio_be_data) ? Py_True : Py_False
    );
}

PyObject *Server_asioControlPanel(Server *self, PyObject *unused)
{
    (void)unused;
    if (self->audio_be_type != PyoAsio)
    {
        PyErr_SetString(PyExc_RuntimeError, "The native ASIO control panel requires audio='asio'.");

        return NULL;
    }

    asig_status status;
    Py_BEGIN_ALLOW_THREADS
    status = asig_asio_control_panel(self->audio_be_data);
    Py_END_ALLOW_THREADS
    if (status != ASIG_OK)
    {
        PyErr_SetString(PyExc_RuntimeError, "Open and stop the native ASIO server before showing its control panel.");

        return NULL;
    }

    Py_RETURN_NONE;
}

static int collect_asio_device(void *context, const char *id, const char *name)
{
    PyObject *device = Py_BuildValue("{s:s,s:s}", "id", id, "name", name);
    if (!device)
    {
        return 0;
    }

    int result = PyList_Append(context, device);
    Py_DECREF(device);

    return result == 0;
}

PyObject *pyo_asio_devices(PyObject *module, PyObject *unused)
{
    (void)module;
    (void)unused;
    PyObject *devices = PyList_New(0);
    if (!devices)
    {
        return NULL;
    }

    asig_status status = asig_asio_enumerate(collect_asio_device, devices);
    if (status != ASIG_OK || PyErr_Occurred())
    {
        Py_DECREF(devices);
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_OSError, "Cannot enumerate registered ASIO drivers.");
        }

        return NULL;
    }

    return devices;
}
