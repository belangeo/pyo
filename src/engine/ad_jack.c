/**************************************************************************
 * Copyright 2009-2016 Olivier Belanger                                   *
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

#include "ad_jack.h"

static int pyo_jack_enabled(void *context)
{
    Server *self = context;

    return self->server_started;
}

static void pyo_jack_render(void *context, const asig_sample *input, float *output)
{
    Server *self = context;
    if (self->duplex && input)
    {
        memcpy(self->input_buffer, input, (size_t)self->dsp.buffer_size * self->ichnls * sizeof(*input));
    }

    if (!self->withJackMidi)
    {
        pyoGetMidiEvents(self);
    }

    Server_process_buffers(self);
    memcpy(output, self->output_buffer, (size_t)self->dsp.buffer_size * self->nchnls * sizeof(*output));
    self->midi_count = 0;
}

static void pyo_jack_midi(void *context, uint32_t frame, const unsigned char *data, size_t size)
{
    Server *self = context;
    if (self->midi_count < PYO_MIDI_EVENT_CAPACITY)
    {
        int data1 = size > 1 ? data[1] : 0;
        int data2 = size > 2 ? data[2] : 0;
        PyoMidiEvent *event = &self->midiEvents[self->midi_count++];
        event->message = PyoMidi_Message(data[0], data1, data2);
        event->timestamp = (long)frame;
    }
}

static void pyo_jack_transport(void *context, jack_transport_state_t state)
{
    Server *self = context;
    if (!self->server_booted || (jack_transport_state_t)self->jack_transport_state == state)
    {
        return;
    }

    PyGILState_STATE gil = PyGILState_Ensure();
    PyObject *result = NULL;
    if (state == JackTransportStopped && self->server_started)
    {
        result = Server_stop(self);
    }
    else if (state == JackTransportRolling && !self->server_started)
    {
        result = Server_start(self);
    }

    Py_XDECREF(result);
    self->jack_transport_state = state;
    PyGILState_Release(gil);
}

static int pyo_jack_shutdown_pending(void *context)
{
    Server *self = context;
    if (self->audio_be_type == PyoJack && self->audio_be_data &&
        !asig_jack_is_usable(self->audio_be_data) && self->server_booted)
    {
        PyObject *result = Server_shutdown(self);
        Py_XDECREF(result);
        Server_warning(self, "JACK became unavailable or changed configuration. Pyo Server shut down.\n");
    }

    Py_DECREF(self);

    return 0;
}

static void pyo_jack_unavailable(void *context)
{
    /* Defer cleanup: JACK notification callbacks must never close their own client. */
    Server *self = context;
    PyGILState_STATE gil = PyGILState_Ensure();
    Py_INCREF(self);
    if (Py_AddPendingCall(pyo_jack_shutdown_pending, self) != 0)
    {
        Py_DECREF(self);
    }

    PyGILState_Release(gil);
}

static void pyo_jack_connect_list(Server *self, jack_port_t *port, PyObject *names)
{
    if (!PyList_Check(names))
    {
        Server_error(self, "Jack connection names must be a list of strings.\n");
        return;
    }

    for (Py_ssize_t index = 0; index < PyList_Size(names); index++)
    {
        const char *name = PyUnicode_AsUTF8(PyList_GetItem(names, index));
        asig_status status;
        if (!name)
        {
            PyErr_Print();
            continue;
        }

        Py_BEGIN_ALLOW_THREADS
        status = asig_jack_connect(self->audio_be_data, port, name);
        Py_END_ALLOW_THREADS

        if (status != ASIG_OK)
        {
            Server_error(self, "Jack cannot connect port '%s'.\n", name);
        }
    }
}

static void pyo_jack_connect_channels(Server *self, jack_port_t **ports, int channels, PyObject *names)
{
    Py_ssize_t count = PyList_Check(names) ? PyList_Size(names) : -1;
    if (count == 0)
    {
        return;
    }

    if (count != channels)
    {
        Server_error(self, "Jack connection list size does not match the channel count.\n");
        return;
    }

    for (int channel = 0; channel < channels; channel++)
    {
        pyo_jack_connect_list(self, ports[channel], PyList_GetItem(names, channel));
    }
}

static void Server_jack_autoconnect(Server *self)
{
    PyoJackBackendData *backend = self->audio_be_data;
    asig_status status;
    Py_BEGIN_ALLOW_THREADS
    status = asig_jack_autoconnect(backend, self->jackautoin && self->duplex, self->jackautoout);
    Py_END_ALLOW_THREADS

    if (status != ASIG_OK)
    {
        Server_warning(self, "Jack could not connect all requested system audio ports.\n");
    }

    if (self->duplex)
    {
        pyo_jack_connect_channels(self, backend->input_ports, self->ichnls, self->jackAutoConnectInputPorts);
    }

    pyo_jack_connect_channels(self, backend->output_ports, self->nchnls, self->jackAutoConnectOutputPorts);
    if (self->withJackMidi)
    {
        pyo_jack_connect_list(self, backend->midi_input_port, self->jackAutoConnectMidiInputPort);
        pyo_jack_connect_list(self, backend->midi_output_port, self->jackAutoConnectMidiOutputPort);
    }
}

int Server_jack_init(Server *self)
{
    asig_jack_config config = {0};
    asig_status status;
    PyoJackBackendData *backend = PyMem_RawCalloc(1, sizeof(*backend));
    if (!backend)
    {
        return -1;
    }

    self->audio_be_data = backend;
    config.client_name = self->serverName;
    config.input_channels = self->duplex ? self->ichnls : 0;
    config.input_offset = self->input_offset;
    config.output_offset = self->output_offset;
    config.midi = self->withJackMidi;
    config.hooks.context = self;
    config.hooks.enabled = pyo_jack_enabled;
    config.hooks.render = pyo_jack_render;
    config.hooks.midi = pyo_jack_midi;
    config.hooks.unavailable = pyo_jack_unavailable;
    if (self->isJackTransportSlave)
    {
        config.hooks.transport = pyo_jack_transport;
    }

    /* Boot negotiates dimensions before the Python server allocates its buffers. */
    self->dsp.nchnls = self->nchnls;
    Py_BEGIN_ALLOW_THREADS
    status = asig_jack_open(backend, &self->dsp, &config);
    Py_END_ALLOW_THREADS

    if (status != ASIG_OK)
    {
        Server_error(self, "Jack unable to initialize standalone backend (status %d).\n", status);
        return -1;
    }

    snprintf(self->serverName, 32, "%s", jack_get_client_name(backend->client));
    Py_BEGIN_ALLOW_THREADS
    status = asig_jack_activate(backend);
    Py_END_ALLOW_THREADS

    if (status != ASIG_OK)
    {
        Server_error(self, "Jack cannot activate client.\n");
        return -1;
    }

    Server_jack_autoconnect(self);

    return 0;
}

int Server_jack_deinit(Server *self)
{
    PyoJackBackendData *backend = self->audio_be_data;
    asig_status status;
    Py_BEGIN_ALLOW_THREADS
    status = asig_jack_close(backend);
    Py_END_ALLOW_THREADS

    PyMem_RawFree(backend);
    self->audio_be_data = NULL;

    return status == ASIG_OK ? 0 : -1;
}

static int pyo_jack_rename(Server *self, jack_port_t **ports, int channels, PyObject *names)
{
    PyoJackBackendData *backend = self->audio_be_data;
    if (!backend || !ports)
    {
        return -1;
    }

    if (!PyList_Check(names) && !PyUnicode_Check(names))
    {
        Server_error(self, "Jack port names must be a string or a list of strings.\n");
        return -1;
    }

    for (int channel = 0; channel < channels; channel++)
    {
        PyObject *name;
        asig_status status;
        if (PyList_Check(names))
        {
            if (channel >= PyList_Size(names))
            {
                break;
            }

            name = PyList_GetItem(names, channel);
            Py_INCREF(name);
        }
        else if (channels == 1 && (ports == &backend->midi_input_port || ports == &backend->midi_output_port))
        {
            name = names;
            Py_INCREF(name);
        }
        else
        {
            name = PyUnicode_FromFormat("%U_%d", names, channel);
        }

        const char *text = name ? PyUnicode_AsUTF8(name) : NULL;
        if (!text)
        {
            Py_XDECREF(name);
            PyErr_Print();
            return -1;
        }

        Py_BEGIN_ALLOW_THREADS
        status = asig_jack_rename(backend, ports[channel], text);
        Py_END_ALLOW_THREADS

        Py_DECREF(name);
        if (status != ASIG_OK)
        {
            Server_error(self, "Jack cannot change port short name.\n");
        }
    }

    return 0;
}

int jack_input_port_set_names(Server *self)
{
    PyoJackBackendData *backend = self->audio_be_data;
    if (!self->duplex || !backend)
    {
        return -1;
    }

    return pyo_jack_rename(self, backend->input_ports, self->ichnls, self->jackInputPortNames);
}

int jack_output_port_set_names(Server *self)
{
    PyoJackBackendData *backend = self->audio_be_data;

    return backend ? pyo_jack_rename(self, backend->output_ports, self->nchnls, self->jackOutputPortNames) : -1;
}

int jack_midi_input_port_set_name(Server *self)
{
    PyoJackBackendData *backend = self->audio_be_data;

    return backend ? pyo_jack_rename(self, &backend->midi_input_port, 1, self->jackMidiInputPortName) : -1;
}

int jack_midi_output_port_set_name(Server *self)
{
    PyoJackBackendData *backend = self->audio_be_data;

    return backend ? pyo_jack_rename(self, &backend->midi_output_port, 1, self->jackMidiOutputPortName) : -1;
}

int Server_jack_start(Server *self)
{
    return asig_jack_is_usable(self->audio_be_data) ? 0 : -1;
}

int Server_jack_stop(Server *self)
{
    (void)self;

    return 0;
}

static void pyo_jack_send(Server *self, int status, int data1, int data2, int chan, long timestamp)
{
    unsigned char data[3] = {(unsigned char)(status | (chan > 0 ? chan - 1 : 0)), data1, data2};
    uint64_t frame = Server_getElapsedTime(self) + (uint64_t)(timestamp * 0.001 * self->dsp.sampling_rate);
    size_t size = status == 0xC0 || status == 0xD0 ? 2 : 3;
    asig_jack_send_midi(self->audio_be_data, frame, data, size);
}

void jack_noteout(Server *self, int pit, int vel, int chan, long timestamp)
{
    pyo_jack_send(self, 0x90, pit, vel, chan, timestamp);
}

void jack_afterout(Server *self, int pit, int vel, int chan, long timestamp)
{
    pyo_jack_send(self, 0xA0, pit, vel, chan, timestamp);
}

void jack_ctlout(Server *self, int ctlnum, int value, int chan, long timestamp)
{
    pyo_jack_send(self, 0xB0, ctlnum, value, chan, timestamp);
}

void jack_programout(Server *self, int value, int chan, long timestamp)
{
    pyo_jack_send(self, 0xC0, value, 0, chan, timestamp);
}

void jack_pressout(Server *self, int value, int chan, long timestamp)
{
    pyo_jack_send(self, 0xD0, value, 0, chan, timestamp);
}

void jack_bendout(Server *self, int value, int chan, long timestamp)
{
    pyo_jack_send(self, 0xE0, value & 127, (value >> 7) & 127, chan, timestamp);
}

void jack_makenote(Server *self, int pit, int vel, int dur, int chan)
{
    pyo_jack_send(self, 0x90, pit, vel, chan, 0);
    pyo_jack_send(self, 0x90, pit, 0, chan, dur);
}
