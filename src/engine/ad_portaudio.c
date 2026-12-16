/**************************************************************************
 * Copyright 2009-2018 Olivier Belanger                                   *
 *                                                                        *
 * This file is part of pyo, a python module to help digital signal       *
 * processing script creation.                                            *
 *                                                                        *
 * pyo is free software: you can redistribute it and/or modify            *
 * it under the terms of the GNU Lesser General Public License as         *
 * published by the Free Software Foundation, either version 3 of the     *
 * License, or (at your option) any later version.                        *
 *                                                                        *
 * pyo is distributed in the hope that it will be useful,                 *
 * but WITHOUT ANY WARRANTY; without even the implied warranty of         *
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the          *
 * GNU Lesser General Public License for more details.                    *
 *                                                                        *
 * You should have received a copy of the GNU Lesser General Public       *
 * License along with pyo.  If not, see <http://www.gnu.org/licenses/>.   *
 *************************************************************************/

#include "ad_portaudio.h"

#include <limits.h>

static void pyo_portaudio_render(void *context, const asig_sample *input, float *output)
{
    Server *self = context;
    if (self->withPortMidi)
    {
        pyoGetMidiEvents(self);
    }

    if (self->duplex && input)
    {
        memcpy(self->input_buffer, input, (size_t)self->dsp.buffer_size * self->ichnls * sizeof(*input));
    }

    Server_process_buffers(self);
    memcpy(output, self->output_buffer, (size_t)self->dsp.buffer_size * self->nchnls * sizeof(*output));
    self->midi_count = 0;
}

int Server_pa_in_callback(Server *self)
{
    return asig_portaudio_is_callback_thread(self->audio_be_data);
}

int Server_pa_init(Server *self)
{
    asig_portaudio_config config = {0};
    asig_portaudio *backend = PyMem_RawCalloc(1, sizeof(*backend));
    asig_status status;
    if (!backend)
    {
        return -1;
    }

    self->audio_be_data = backend;
    config.input_device = self->input;
    config.output_device = self->output;
    config.input_channels = self->duplex ? self->ichnls : 0;
    config.input_offset = self->input_offset;
    config.output_offset = self->output_offset;
    config.clamp_channels = 1;
    config.required_host = (PaHostApiTypeId)self->portaudio_host_type;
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
    config.prefer_alsa_device_zero = 1;
    config.render = pyo_portaudio_render;
    config.context = self;
    Py_BEGIN_ALLOW_THREADS
    status = asig_server_configure(&self->dsp, self->dsp.sampling_rate, self->dsp.buffer_size, self->nchnls);
    if (status == ASIG_OK)
    {
        status = asig_portaudio_open(backend, &self->dsp, &config);
    }

    Py_END_ALLOW_THREADS
    PyMem_RawFree(inputs);
    PyMem_RawFree(outputs);

    if (status != ASIG_OK)
    {
        Server_error(self, "PortAudio could not open the selected audio device (status %d).\n", status);

        return -1;
    }

    asig_portaudio_get_config(backend, &config);
    self->input = config.input_device;
    self->output = config.output_device;
    self->input_offset = config.input_offset;
    self->output_offset = config.output_offset;
    if (self->duplex)
    {
        self->ichnls = config.input_channels;
    }

    self->nchnls = self->dsp.nchnls;

    return 0;
}

int Server_pa_deinit(Server *self)
{
    asig_portaudio *backend = self->audio_be_data;
    asig_status status;
    Py_BEGIN_ALLOW_THREADS
    status = asig_portaudio_close(backend);
    Py_END_ALLOW_THREADS

    if (status != ASIG_INVALID_ARGUMENT)
    {
        PyMem_RawFree(backend);
        self->audio_be_data = NULL;
    }

    return status == ASIG_OK ? 0 : -1;
}

int Server_pa_start(Server *self)
{
    asig_status status;
    Py_BEGIN_ALLOW_THREADS
    status = asig_portaudio_activate(self->audio_be_data);
    Py_END_ALLOW_THREADS

    return status == ASIG_OK ? 0 : -1;
}

int Server_pa_stop(Server *self)
{
    asig_status status;
    Py_BEGIN_ALLOW_THREADS
    status = asig_portaudio_deactivate(self->audio_be_data);
    Py_END_ALLOW_THREADS

    if (status == ASIG_OK)
    {
        self->server_started = 0;
        self->server_stopped = 1;
    }

    return status == ASIG_OK ? 0 : -1;
}

static int pyo_portaudio_acquire(void)
{
    PaError error;
    Py_BEGIN_ALLOW_THREADS
    error = asig_portaudio_acquire();
    Py_END_ALLOW_THREADS

    if (error != paNoError)
    {
        PySys_WriteStdout("PortAudio initialization failed: %s\n", asig_portaudio_error_text(error));
    }

    return error == paNoError;
}

static void pyo_portaudio_release(void)
{
    Py_BEGIN_ALLOW_THREADS
    asig_portaudio_release();
    Py_END_ALLOW_THREADS
}

static PyObject *pyo_portaudio_name(const char *name)
{
    const char *text = name ? name : "???";

    return PyUnicode_DecodeUTF8(text, strlen(text), "replace");
}

PyObject *portaudio_get_version(PyObject *self, PyObject *unused)
{
    (void)self;
    (void)unused;

    return PyLong_FromLong(asig_portaudio_version());
}

PyObject *portaudio_get_version_text(PyObject *self, PyObject *unused)
{
    (void)self;
    (void)unused;

    return pyo_portaudio_name(asig_portaudio_version_text());
}

PyObject *portaudio_count_host_apis(PyObject *self, PyObject *unused)
{
    (void)self;
    (void)unused;

    if (!pyo_portaudio_acquire())
    {
        Py_RETURN_NONE;
    }

    int count = asig_portaudio_host_count();
    pyo_portaudio_release();

    return PyLong_FromLong(count);
}

PyObject *portaudio_get_default_host_api(PyObject *self, PyObject *unused)
{
    (void)self;
    (void)unused;

    if (!pyo_portaudio_acquire())
    {
        Py_RETURN_NONE;
    }

    int host = asig_portaudio_default_host();
    pyo_portaudio_release();

    return PyLong_FromLong(host);
}

PyObject *portaudio_get_host_apis(PyObject *self, PyObject *unused)
{
    (void)self;
    (void)unused;
    if (asig_portaudio_acquire() != paNoError)
    {
        PyErr_SetString(PyExc_RuntimeError, "Cannot initialize PortAudio for host discovery.");

        return NULL;
    }

    PyObject *result = PyList_New(0);
    int count = asig_portaudio_host_count();
    if (count < 0 && result)
    {
        Py_CLEAR(result);
        PyErr_SetString(PyExc_RuntimeError, "Cannot enumerate PortAudio host APIs.");
    }

    for (int index = 0; result && index < count; index++)
    {
        const PaHostApiInfo *info = asig_portaudio_host_info(index);
        if (!info)
        {
            Py_CLEAR(result);
            PyErr_SetString(PyExc_RuntimeError, "PortAudio returned an invalid host API descriptor.");
            break;
        }

        PyObject *item = Py_BuildValue(
            "{s:i,s:i,s:s,s:i,s:i,s:i}",
            "index",
            index,
            "type",
            info->type,
            "name",
            info->name,
            "device_count",
            info->deviceCount,
            "default_input",
            info->defaultInputDevice,
            "default_output",
            info->defaultOutputDevice
        );
        if (!item || PyList_Append(result, item) < 0)
        {
            Py_CLEAR(result);
        }

        Py_XDECREF(item);
    }

    asig_portaudio_release();

    return result;
}

PyObject *portaudio_asio_info(PyObject *self, PyObject *arg)
{
    (void)self;
    long device = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (device < 0 || device > INT_MAX)
    {
        PyErr_SetString(PyExc_ValueError, "ASIO device index must be a nonnegative integer.");

        return NULL;
    }

    if (asig_portaudio_acquire() != paNoError)
    {
        PyErr_SetString(PyExc_RuntimeError, "Cannot initialize PortAudio.");

        return NULL;
    }

    long minimum, maximum, preferred, granularity;
    PaError error = asig_portaudio_asio_buffer_sizes((int)device, &minimum, &maximum, &preferred, &granularity);
    PyObject *result = NULL;
    if (error == paNoError)
    {
        const PaDeviceInfo *info = asig_portaudio_device_info((int)device);
        PyObject *names[2] = {PyList_New(0), PyList_New(0)};
        if (info && names[0] && names[1])
        {
            for (int direction = 0; direction < 2 && !PyErr_Occurred(); direction++)
            {
                int count = direction ? info->maxOutputChannels : info->maxInputChannels;
                for (int channel = 0; channel < count; channel++)
                {
                    const char *name;
                    error = asig_portaudio_asio_channel_name((int)device, !direction, channel, &name);
                    if (error != paNoError)
                    {
                        PyErr_SetString(PyExc_RuntimeError, asig_portaudio_error_text(error));
                        break;
                    }

                    PyObject *text = PyUnicode_DecodeLocale(name, "surrogateescape");
                    if (!text || PyList_Append(names[direction], text) < 0)
                    {
                        Py_XDECREF(text);
                        break;
                    }

                    Py_DECREF(text);
                }
            }

            if (!PyErr_Occurred())
            {
                result = Py_BuildValue(
                    "{s:l,s:l,s:l,s:l,s:O,s:O}",
                    "minimum_frames",
                    minimum,
                    "maximum_frames",
                    maximum,
                    "preferred_frames",
                    preferred,
                    "granularity",
                    granularity,
                    "input_channels",
                    names[0],
                    "output_channels",
                    names[1]
                );
            }
        }

        Py_XDECREF(names[0]);
        Py_XDECREF(names[1]);
    }

    asig_portaudio_release();
    if (!result && !PyErr_Occurred())
    {
        PyErr_SetString(PyExc_RuntimeError, asig_portaudio_error_text(error));
    }

    return result;
}

PyObject *portaudio_count_devices(PyObject *self, PyObject *unused)
{
    (void)self;
    (void)unused;

    if (!pyo_portaudio_acquire())
    {
        Py_RETURN_NONE;
    }

    int count = asig_portaudio_device_count();
    pyo_portaudio_release();

    return PyLong_FromLong(count);
}

PyObject *portaudio_list_host_apis(PyObject *self, PyObject *unused)
{
    (void)self;
    (void)unused;

    if (!pyo_portaudio_acquire())
    {
        Py_RETURN_NONE;
    }

    int count = asig_portaudio_host_count();
    PySys_WriteStdout("Host APIS:\n");
    for (int index = 0; index < count; index++)
    {
        const PaHostApiInfo *info = asig_portaudio_host_info(index);
        if (info)
        {
            PySys_WriteStdout(
                "index: %i, id: %i, name: %s, num devices: %i, default in: %i, default out: %i\n",
                index,
                (int)info->type,
                info->name,
                info->deviceCount,
                info->defaultInputDevice,
                info->defaultOutputDevice
            );
        }
    }

    PySys_WriteStdout("\n");
    pyo_portaudio_release();

    Py_RETURN_NONE;
}

PyObject *portaudio_list_devices(PyObject *self, PyObject *unused)
{
    (void)self;
    (void)unused;

    if (!pyo_portaudio_acquire())
    {
        Py_RETURN_NONE;
    }

    int count = asig_portaudio_device_count();
    PySys_WriteStdout("AUDIO devices:\n");
    for (int index = 0; index < count; index++)
    {
        const PaDeviceInfo *info = asig_portaudio_device_info(index);
        if (!info)
        {
            continue;
        }

        for (int output = 0; output < 2; output++)
        {
            if (output ? info->maxOutputChannels : info->maxInputChannels)
            {
                PySys_WriteStdout(
                    "%i: %s, name: %s, host api index: %i, default sr: %i Hz, latency: %f s\n",
                    index,
                    output ? "OUT" : "IN",
                    info->name,
                    info->hostApi,
                    (int)info->defaultSampleRate,
                    output ? info->defaultLowOutputLatency : info->defaultLowInputLatency
                );
            }
        }
    }

    PySys_WriteStdout("\n");
    pyo_portaudio_release();

    Py_RETURN_NONE;
}

PyObject *portaudio_get_devices_infos(PyObject *self, PyObject *unused)
{
    (void)self;
    (void)unused;

    PyObject *inputs = PyDict_New();
    PyObject *outputs = PyDict_New();
    if (!inputs || !outputs)
    {
        Py_XDECREF(inputs);
        Py_XDECREF(outputs);

        return NULL;
    }

    if (pyo_portaudio_acquire())
    {
        int count = asig_portaudio_device_count();
        for (int index = 0; index < count && !PyErr_Occurred(); index++)
        {
            const PaDeviceInfo *info = asig_portaudio_device_info(index);
            if (!info)
            {
                continue;
            }

            for (int output = 0; output < 2 && !PyErr_Occurred(); output++)
            {
                if (!(output ? info->maxOutputChannels : info->maxInputChannels))
                {
                    continue;
                }

                PyObject *name = pyo_portaudio_name(info->name);
                PyObject *key = PyLong_FromLong(index);
                PyObject *details = name ? Py_BuildValue(
                    "{s:O,s:i,s:i,s:d}",
                    "name",
                    name,
                    "host api index",
                    info->hostApi,
                    "default sr",
                    (int)info->defaultSampleRate,
                    "latency",
                    output ? info->defaultLowOutputLatency : info->defaultLowInputLatency
                ) : NULL;
                if (details && key)
                {
                    PyDict_SetItem(output ? outputs : inputs, key, details);
                }

                Py_XDECREF(details);
                Py_XDECREF(key);
                Py_XDECREF(name);
            }
        }

        pyo_portaudio_release();
    }

    if (PyErr_Occurred())
    {
        Py_DECREF(inputs);
        Py_DECREF(outputs);

        return NULL;
    }

    return Py_BuildValue("NN", inputs, outputs);
}

static PyObject *pyo_portaudio_devices(int output)
{
    PyObject *names = PyList_New(0);
    PyObject *ids = PyList_New(0);
    if (!names || !ids)
    {
        Py_XDECREF(names);
        Py_XDECREF(ids);

        return NULL;
    }

    if (pyo_portaudio_acquire())
    {
        int count = asig_portaudio_device_count();
        for (int index = 0; index < count && !PyErr_Occurred(); index++)
        {
            const PaDeviceInfo *info = asig_portaudio_device_info(index);
            if (info && (output ? info->maxOutputChannels : info->maxInputChannels))
            {
                PyObject *name = pyo_portaudio_name(info->name);
                PyObject *id = PyLong_FromLong(index);
                if (name && id)
                {
                    PyList_Append(names, name);
                    PyList_Append(ids, id);
                }

                Py_XDECREF(name);
                Py_XDECREF(id);
            }
        }

        pyo_portaudio_release();
    }

    if (PyErr_Occurred())
    {
        Py_DECREF(names);
        Py_DECREF(ids);

        return NULL;
    }

    return Py_BuildValue("NN", names, ids);
}

PyObject *portaudio_get_output_devices(PyObject *self, PyObject *unused)
{
    (void)self;
    (void)unused;

    return pyo_portaudio_devices(1);
}

PyObject *portaudio_get_input_devices(PyObject *self, PyObject *unused)
{
    (void)self;
    (void)unused;

    return pyo_portaudio_devices(0);
}

static PyObject *pyo_portaudio_max_channels(PyObject *arg, int output)
{
    long device = PyLong_AsLong(arg);
    if (device == -1 && PyErr_Occurred())
    {
        return NULL;
    }

    if (!pyo_portaudio_acquire())
    {
        Py_RETURN_NONE;
    }

    const PaDeviceInfo *info = device >= 0 && device <= INT_MAX ? asig_portaudio_device_info((int)device) : NULL;
    int channels = info ? (output ? info->maxOutputChannels : info->maxInputChannels) : 0;
    int found = info != NULL;
    pyo_portaudio_release();
    if (!found)
    {
        Py_RETURN_NONE;
    }

    return PyLong_FromLong(channels);
}

PyObject *portaudio_get_output_max_channels(PyObject *self, PyObject *arg)
{
    (void)self;

    return pyo_portaudio_max_channels(arg, 1);
}

PyObject *portaudio_get_input_max_channels(PyObject *self, PyObject *arg)
{
    (void)self;

    return pyo_portaudio_max_channels(arg, 0);
}

PyObject *portaudio_get_default_input(PyObject *self, PyObject *unused)
{
    (void)self;
    (void)unused;

    if (!pyo_portaudio_acquire())
    {
        Py_RETURN_NONE;
    }

    int device = asig_portaudio_default_input();
    pyo_portaudio_release();

    return PyLong_FromLong(device);
}

PyObject *portaudio_get_default_output(PyObject *self, PyObject *unused)
{
    (void)self;
    (void)unused;

    if (!pyo_portaudio_acquire())
    {
        Py_RETURN_NONE;
    }

    int device = asig_portaudio_default_output();
    pyo_portaudio_release();

    return PyLong_FromLong(device);
}
