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

#include "md_portmidi.h"

void portmidiGetEvents(Server *self)
{
    asig_midi_event events[PYO_MIDI_EVENT_CAPACITY];
    size_t capacity = PYO_MIDI_EVENT_CAPACITY - self->midi_count;
    size_t count = 0;
    asig_portmidi_read(self->midi_be_data, events, capacity, &count);
    for (size_t index = 0; index < count; index++)
    {
        self->midiEvents[self->midi_count].message = events[index].message;
        self->midiEvents[self->midi_count++].timestamp = events[index].timestamp;
    }
}

int Server_pm_init(Server *self)
{
    asig_portmidi_config config = {0};
    asig_portmidi *backend;
    asig_status status;
    int input = self->midi_input;
    int output = self->midi_output;
    self->midiin_count = self->midiout_count = 0;
    self->withPortMidi = self->withPortMidiOut = 0;
    if (!self->midiActive)
    {
        return 0;
    }

    backend = PyMem_RawCalloc(1, sizeof(*backend));
    if (!backend)
    {
        return -1;
    }

    self->midi_be_data = backend;
    config.input_devices = &input;
    config.input_count = 1;
    config.output_devices = &output;
    config.output_count = 1;
    config.allow_ms_mapper = self->allowMMMapper;
    config.input_filter = PM_FILT_ACTIVE | PM_FILT_CLOCK;
    Py_BEGIN_ALLOW_THREADS
    status = asig_portmidi_open(backend, &config);
    Py_END_ALLOW_THREADS

    if (status != ASIG_OK)
    {
        Server_warning(self, "PortMidi could not open MIDI devices (status %d).\n", status);

        return -1;
    }

    self->midiin_count = (int)asig_portmidi_count(backend, 0);
    self->midiout_count = (int)asig_portmidi_count(backend, 1);
    self->withPortMidi = self->midiin_count > 0;
    self->withPortMidiOut = self->midiout_count > 0;
    self->midi_count = 0;
    if (input == -1 && self->withPortMidi)
    {
        self->midi_input = asig_portmidi_device(backend, 0, 0);
    }

    if (output == -1 && self->withPortMidiOut)
    {
        self->midi_output = asig_portmidi_device(backend, 1, 0);
    }

    return 0;
}

int Server_pm_deinit(Server *self)
{
    asig_portmidi *backend = self->midi_be_data;
    asig_status status;
    Py_BEGIN_ALLOW_THREADS
    status = asig_portmidi_close(backend);
    Py_END_ALLOW_THREADS

    if (status != ASIG_INVALID_ARGUMENT)
    {
        PyMem_RawFree(backend);
        self->midi_be_data = NULL;
    }

    self->withPortMidi = self->withPortMidiOut = 0;
    self->midiin_count = self->midiout_count = 0;

    return status == ASIG_OK ? 0 : -1;
}

static void pyo_portmidi_send(Server *self, int status, int data1, int data2, int channel, long timestamp)
{
    uint32_t message = ((uint32_t)(status | (channel > 0 ? channel - 1 : 0)) & 255) |
        (((uint32_t)data1 & 255) << 8) | (((uint32_t)data2 & 255) << 16);
    asig_portmidi_send(self->midi_be_data, -1, (int32_t)message, (int32_t)timestamp);
}

void pm_noteout(Server *self, int pit, int vel, int chan, long timestamp)
{
    pyo_portmidi_send(self, 0x90, pit, vel, chan, timestamp);
}

void pm_afterout(Server *self, int pit, int vel, int chan, long timestamp)
{
    pyo_portmidi_send(self, 0xA0, pit, vel, chan, timestamp);
}

void pm_ctlout(Server *self, int ctlnum, int value, int chan, long timestamp)
{
    pyo_portmidi_send(self, 0xB0, ctlnum, value, chan, timestamp);
}

void pm_programout(Server *self, int value, int chan, long timestamp)
{
    pyo_portmidi_send(self, 0xC0, value, 0, chan, timestamp);
}

void pm_pressout(Server *self, int value, int chan, long timestamp)
{
    pyo_portmidi_send(self, 0xD0, value, 0, chan, timestamp);
}

void pm_bendout(Server *self, int value, int chan, long timestamp)
{
    pyo_portmidi_send(self, 0xE0, value & 127, (value >> 7) & 127, chan, timestamp);
}

void pm_sysexout(Server *self, const unsigned char *msg, size_t size, long timestamp)
{
    asig_portmidi_send_sysex(self->midi_be_data, -1, msg, size, (int32_t)timestamp);
}

void pm_makenote(Server *self, int pit, int vel, int dur, int chan)
{
    asig_portmidi_note(self->midi_be_data, pit, vel, chan, dur);
}

long pm_get_current_time(void)
{
    return asig_portmidi_time();
}

static int pyo_portmidi_acquire(void)
{
    asig_status status;
    Py_BEGIN_ALLOW_THREADS
    status = asig_portmidi_acquire();
    Py_END_ALLOW_THREADS

    if (status != ASIG_OK)
    {
        PySys_WriteStdout("PortMidi initialization failed (status %d).\n", status);
    }

    return status == ASIG_OK;
}

static void pyo_portmidi_release(void)
{
    Py_BEGIN_ALLOW_THREADS
    asig_portmidi_release();
    Py_END_ALLOW_THREADS
}

PyObject *portmidi_count_devices(PyObject *self, PyObject *unused)
{
    (void)self;
    (void)unused;

    if (!pyo_portmidi_acquire())
    {
        Py_RETURN_NONE;
    }

    int count = asig_portmidi_device_count();
    pyo_portmidi_release();

    return PyLong_FromLong(count);
}

PyObject *portmidi_list_devices(PyObject *self, PyObject *unused)
{
    (void)self;
    (void)unused;

    if (!pyo_portmidi_acquire())
    {
        Py_RETURN_NONE;
    }

    PySys_WriteStdout("MIDI devices:\n");
    int count = asig_portmidi_device_count();
    for (int index = 0; index < count; index++)
    {
        const PmDeviceInfo *info = asig_portmidi_device_info(index);
        if (info)
        {
            PySys_WriteStdout(
                "%d: %s, name: %s, interface: %s\n",
                index,
                info->input && info->output ? "IN/OUT" : (info->input ? "IN" : "OUT"),
                info->name,
                info->interf
            );
        }
    }

    PySys_WriteStdout("\n");
    pyo_portmidi_release();

    Py_RETURN_NONE;
}

static PyObject *pyo_portmidi_devices(int output)
{
    PyObject *names = PyList_New(0);
    PyObject *ids = PyList_New(0);
    if (!names || !ids)
    {
        Py_XDECREF(names);
        Py_XDECREF(ids);

        return NULL;
    }

    if (pyo_portmidi_acquire())
    {
        int count = asig_portmidi_device_count();
        for (int index = 0; index < count && !PyErr_Occurred(); index++)
        {
            const PmDeviceInfo *info = asig_portmidi_device_info(index);
            if (info && (output ? info->output : info->input))
            {
                PyObject *name = PyUnicode_DecodeUTF8(info->name, strlen(info->name), "replace");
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

        pyo_portmidi_release();
    }

    if (PyErr_Occurred())
    {
        Py_DECREF(names);
        Py_DECREF(ids);

        return NULL;
    }

    return Py_BuildValue("NN", names, ids);
}

PyObject *portmidi_get_input_devices(PyObject *self, PyObject *unused)
{
    (void)self;
    (void)unused;

    return pyo_portmidi_devices(0);
}

PyObject *portmidi_get_output_devices(PyObject *self, PyObject *unused)
{
    (void)self;
    (void)unused;

    return pyo_portmidi_devices(1);
}

PyObject *portmidi_get_default_input(PyObject *self, PyObject *unused)
{
    (void)self;
    (void)unused;

    if (!pyo_portmidi_acquire())
    {
        Py_RETURN_NONE;
    }

    int device = asig_portmidi_default_input();
    pyo_portmidi_release();

    return PyLong_FromLong(device);
}

PyObject *portmidi_get_default_output(PyObject *self, PyObject *unused)
{
    (void)self;
    (void)unused;

    if (!pyo_portmidi_acquire())
    {
        Py_RETURN_NONE;
    }

    int device = asig_portmidi_default_output();
    pyo_portmidi_release();

    return PyLong_FromLong(device);
}
