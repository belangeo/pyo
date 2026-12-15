/**************************************************************************
 * Copyright 2009-2015 Olivier Belanger                                   *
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

/* Use length-aware Python string parsing for SysEx messages. */
#define PY_SSIZE_T_CLEAN

#include "pyomodule.h"
#include "portmidi_backend.h"
#include "structmember.h"

#include <limits.h>

/* Python lifetime/callback wrapper around the native independent MIDI poller. */
typedef struct
{
    PyObject_HEAD
    asig_portmidi backend;
    PyObject *midi_callable;
    PyObject *midi_devices;
    int active;
    int report_device;
} MidiListener;

/* Python device-selection wrapper around the native MIDI output implementation. */
typedef struct
{
    PyObject_HEAD
    asig_portmidi backend;
    PyObject *midi_devices;
    int active;
} MidiDispatcher;

static int pyo_midi_open(
    asig_portmidi *backend,
    PyObject *devices,
    int output,
    asig_portmidi_receive_fn receive,
    void *context
)
{
    Py_ssize_t count = PyList_Size(devices);
    if (count < 0)
    {
        return -1;
    }

    if (count == 0)
    {
        return 0;
    }

    int *ids = PyMem_Malloc((size_t)count * sizeof(*ids));
    if (!ids)
    {
        PyErr_NoMemory();

        return -1;
    }

    for (Py_ssize_t index = 0; index < count; index++)
    {
        long device = PyLong_AsLong(PyList_GetItem(devices, index));
        if (PyErr_Occurred() || device < INT_MIN || device > INT_MAX)
        {
            PyMem_Free(ids);
            if (!PyErr_Occurred())
            {
                PyErr_SetString(PyExc_ValueError, "MIDI device ID is outside the integer range.");
            }

            return -1;
        }

        ids[index] = (int)device;
    }

    asig_portmidi_config config = {0};
    if (output)
    {
        config.output_devices = ids;
        config.output_count = (size_t)count;
    }
    else
    {
        config.input_devices = ids;
        config.input_count = (size_t)count;
    }

    config.allow_ms_mapper = 1;
    config.input_filter = PM_FILT_ACTIVE | PM_FILT_CLOCK;
    config.receive = receive;
    config.context = context;
    asig_status status;
    Py_BEGIN_ALLOW_THREADS
    status = asig_portmidi_open(backend, &config);
    Py_END_ALLOW_THREADS

    PyMem_Free(ids);
    if (status != ASIG_OK)
    {
        PySys_WriteStdout("PortMidi could not open the selected devices (status %d).\n", status);
    }

    return status == ASIG_OK;
}

static PyObject *pyo_midi_device_infos(asig_portmidi *backend, int output)
{
    PyObject *result = PyList_New(0);
    if (!result)
    {
        return NULL;
    }

    size_t count = asig_portmidi_count(backend, output);
    for (size_t index = 0; index < count; index++)
    {
        int device = asig_portmidi_device(backend, output, index);
        const PmDeviceInfo *info = asig_portmidi_device_info(device);
        if (!info)
        {
            continue;
        }

        PyObject *text = PyUnicode_FromFormat("id: %d, name: %s, interface: %s\n", device, info->name, info->interf);
        if (!text || PyList_Append(result, text) < 0)
        {
            Py_XDECREF(text);
            Py_DECREF(result);

            return NULL;
        }

        Py_DECREF(text);
    }

    return result;
}

static PyObject *MidiListener_stop(MidiListener *self);

static int pyo_midi_listener_stop_pending(void *context)
{
    MidiListener *self = context;
    PyObject *result = MidiListener_stop(self);
    Py_XDECREF(result);
    Py_DECREF(self);

    return 0;
}

static int pyo_midi_release_pending(void *context)
{
    Py_DECREF((PyObject *)context);

    return 0;
}

static void pyo_midi_release_thread(void *context)
{
    PyGILState_STATE gil = PyGILState_Ensure();
    Py_DECREF((PyObject *)context);
    PyGILState_Release(gil);
}

static void pyo_midi_receive(void *context, const asig_midi_event *event)
{
    MidiListener *self = context;
    PyGILState_STATE gil = PyGILState_Ensure();
    if (self->active && self->midi_callable)
    {
        Py_INCREF(self);
        unsigned int message = (unsigned int)event->message;
        int status = message & 255;
        int data1 = (message >> 8) & 255;
        int data2 = (message >> 16) & 255;
        PyObject *args = self->report_device ? Py_BuildValue("iiii", status, data1, data2, event->device) :
            Py_BuildValue("iii", status, data1, data2);
        PyObject *result = args ? PyObject_CallObject(self->midi_callable, args) : NULL;
        Py_XDECREF(args);
        if (!result)
        {
            PyErr_Print();
        }

        Py_XDECREF(result);
        if (Py_REFCNT(self) == 1)
        {
            /* Final destruction must run outside the native polling thread. */
            self->active = 0;
            asig_portmidi_stop_polling(&self->backend);
            if (Py_AddPendingCall(pyo_midi_release_pending, self) != 0)
            {
                /* A cleanup thread provides a fallback when Python's pending-call queue is full. */
                PyThread_start_new_thread(pyo_midi_release_thread, self);
            }
        }
        else
        {
            Py_DECREF(self);
        }
    }

    PyGILState_Release(gil);
}

static PyObject *MidiListener_play(MidiListener *self)
{
    if (self->active)
    {
        Py_RETURN_NONE;
    }

    asig_status status;
    Py_BEGIN_ALLOW_THREADS
    status = asig_portmidi_close(&self->backend);
    Py_END_ALLOW_THREADS

    if (status == ASIG_INVALID_ARGUMENT)
    {
        Py_RETURN_NONE;
    }

    int opened = pyo_midi_open(&self->backend, self->midi_devices, 0, pyo_midi_receive, self);
    if (opened < 0)
    {
        return NULL;
    }

    if (opened)
    {
        self->active = 1;
        Py_BEGIN_ALLOW_THREADS
        status = asig_portmidi_start_polling(&self->backend);
        Py_END_ALLOW_THREADS

        if (status != ASIG_OK)
        {
            self->active = 0;
            Py_BEGIN_ALLOW_THREADS
            asig_portmidi_close(&self->backend);
            Py_END_ALLOW_THREADS
        }
    }

    Py_RETURN_NONE;
}

static PyObject *MidiListener_stop(MidiListener *self)
{
    self->active = 0;
    if (asig_portmidi_is_poll_thread(&self->backend))
    {
        asig_portmidi_stop_polling(&self->backend);
        Py_INCREF(self);
        if (Py_AddPendingCall(pyo_midi_listener_stop_pending, self) != 0)
        {
            Py_DECREF(self);
        }

        Py_RETURN_NONE;
    }

    Py_BEGIN_ALLOW_THREADS
    asig_portmidi_close(&self->backend);
    Py_END_ALLOW_THREADS

    Py_RETURN_NONE;
}

static int MidiListener_traverse(MidiListener *self, visitproc visit, void *arg)
{
    Py_VISIT(self->midi_callable);
    Py_VISIT(self->midi_devices);

    return 0;
}

static int MidiListener_clear(MidiListener *self)
{
    self->active = 0;
    Py_BEGIN_ALLOW_THREADS
    asig_portmidi_close(&self->backend);
    Py_END_ALLOW_THREADS

    Py_CLEAR(self->midi_callable);
    Py_CLEAR(self->midi_devices);

    return 0;
}

static void MidiListener_dealloc(MidiListener *self)
{
    PyObject_GC_UnTrack(self);
    MidiListener_clear(self);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *MidiListener_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *callback;
    PyObject *devices;
    int report;
    /* Public Python constructor keywords. */
    static char *keywords[] = {"midicallable", "mididevice", "reportdevice", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OOi", keywords, &callback, &devices, &report))
    {
        return NULL;
    }

    if (!PyCallable_Check(callback) || !PyList_Check(devices))
    {
        PyErr_SetString(PyExc_TypeError, "MidiListener requires a callable and a list of device IDs.");

        return NULL;
    }

    MidiListener *self = (MidiListener *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    Py_INCREF(callback);
    Py_INCREF(devices);
    self->midi_callable = callback;
    self->midi_devices = devices;
    self->report_device = report;

    return (PyObject *)self;
}

static PyObject *MidiListener_setMidiFunction(MidiListener *self, PyObject *callback)
{
    if (!PyCallable_Check(callback))
    {
        PyErr_SetString(PyExc_TypeError, "MidiListener callback must be callable.");

        return NULL;
    }

    Py_INCREF(callback);
    Py_XSETREF(self->midi_callable, callback);

    Py_RETURN_NONE;
}

static PyObject *MidiListener_getDeviceInfos(MidiListener *self)
{
    return pyo_midi_device_infos(&self->backend, 0);
}

/* Python listener methods, retaining the existing binding interface. */
static PyMethodDef MidiListener_methods[] = {
    {"play", (PyCFunction)MidiListener_play, METH_NOARGS, "Start native MIDI polling."},
    {"stop", (PyCFunction)MidiListener_stop, METH_NOARGS, "Stop native MIDI polling and close ports."},
    {"setMidiFunction", (PyCFunction)MidiListener_setMidiFunction, METH_O, "Set the MIDI callback."},
    {"getDeviceInfos", (PyCFunction)MidiListener_getDeviceInfos, METH_NOARGS, "Get opened device information."},
    {NULL}
};

/* Python garbage-collection and method slots for the listener wrapper. */
static PyType_Slot MidiListener_slots[] = {
    {Py_tp_dealloc, MidiListener_dealloc},
    {Py_tp_traverse, MidiListener_traverse},
    {Py_tp_clear, MidiListener_clear},
    {Py_tp_methods, MidiListener_methods},
    {Py_tp_new, MidiListener_new},
    {Py_tp_doc, "Native MIDI input listener."},
    {0, NULL}
};

/* Public listener type description, instantiated per Python module. */
static PyType_Spec MidiListener_spec = {
    "_pyo.MidiListener_base", sizeof(MidiListener), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, MidiListener_slots
};

PyTypeObject *PyoCreateMidiListenerType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MidiListener_spec, NULL);
}

static int MidiDispatcher_traverse(MidiDispatcher *self, visitproc visit, void *arg)
{
    Py_VISIT(self->midi_devices);

    return 0;
}

static int MidiDispatcher_clear(MidiDispatcher *self)
{
    self->active = 0;
    Py_BEGIN_ALLOW_THREADS
    asig_portmidi_close(&self->backend);
    Py_END_ALLOW_THREADS

    Py_CLEAR(self->midi_devices);

    return 0;
}

static void MidiDispatcher_dealloc(MidiDispatcher *self)
{
    PyObject_GC_UnTrack(self);
    MidiDispatcher_clear(self);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *MidiDispatcher_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *devices;
    /* Public Python constructor keywords. */
    static char *keywords[] = {"mididevice", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O", keywords, &devices))
    {
        return NULL;
    }

    if (!PyList_Check(devices))
    {
        PyErr_SetString(PyExc_TypeError, "MidiDispatcher requires a list of device IDs.");

        return NULL;
    }

    MidiDispatcher *self = (MidiDispatcher *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    Py_INCREF(devices);
    self->midi_devices = devices;

    return (PyObject *)self;
}

static PyObject *MidiDispatcher_play(MidiDispatcher *self)
{
    if (!self->active)
    {
        int opened = pyo_midi_open(&self->backend, self->midi_devices, 1, NULL, NULL);
        if (opened < 0)
        {
            return NULL;
        }

        self->active = opened;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiDispatcher_stop(MidiDispatcher *self)
{
    self->active = 0;
    Py_BEGIN_ALLOW_THREADS
    asig_portmidi_close(&self->backend);
    Py_END_ALLOW_THREADS

    Py_RETURN_NONE;
}

static int pyo_midi_output_target(asig_portmidi *backend, int device)
{
    size_t count = asig_portmidi_count(backend, 1);
    if (device == -1)
    {
        return -1;
    }

    for (size_t index = 0; index < count; index++)
    {
        if (asig_portmidi_device(backend, 1, index) == device)
        {
            return device;
        }
    }

    return asig_portmidi_device(backend, 1, 0);
}

static PyObject *MidiDispatcher_send(MidiDispatcher *self, PyObject *args)
{
    int status;
    int data1;
    int data2;
    int device;
    long delay;
    if (!PyArg_ParseTuple(args, "iiili", &status, &data1, &data2, &delay, &device))
    {
        return NULL;
    }

    uint32_t message = ((uint32_t)status & 255) | (((uint32_t)data1 & 255) << 8) | (((uint32_t)data2 & 255) << 16);
    asig_portmidi_send(&self->backend, pyo_midi_output_target(&self->backend, device), message, (int32_t)delay);

    Py_RETURN_NONE;
}

static PyObject *MidiDispatcher_sendx(MidiDispatcher *self, PyObject *args)
{
    const unsigned char *message;
    Py_ssize_t size;
    int device;
    long delay;
    if (!PyArg_ParseTuple(args, "s#li", &message, &size, &delay, &device))
    {
        return NULL;
    }

    asig_status result = asig_portmidi_send_sysex(
        &self->backend,
        pyo_midi_output_target(&self->backend, device),
        message,
        (size_t)size,
        (int32_t)delay
    );
    if (result == ASIG_INVALID_ARGUMENT && self->active)
    {
        PyErr_SetString(PyExc_ValueError, "SysEx must begin with F0 and end with F7.");

        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiDispatcher_getDeviceInfos(MidiDispatcher *self)
{
    return pyo_midi_device_infos(&self->backend, 1);
}

/* Python dispatcher methods, retaining the existing binding interface. */
static PyMethodDef MidiDispatcher_methods[] = {
    {"play", (PyCFunction)MidiDispatcher_play, METH_NOARGS, "Open native MIDI output ports."},
    {"stop", (PyCFunction)MidiDispatcher_stop, METH_NOARGS, "Close native MIDI output ports."},
    {"send", (PyCFunction)MidiDispatcher_send, METH_VARARGS, "Send a short MIDI message."},
    {"sendx", (PyCFunction)MidiDispatcher_sendx, METH_VARARGS, "Send a complete SysEx message."},
    {"getDeviceInfos", (PyCFunction)MidiDispatcher_getDeviceInfos, METH_NOARGS, "Get opened device information."},
    {NULL}
};

/* Python garbage-collection and method slots for the dispatcher wrapper. */
static PyType_Slot MidiDispatcher_slots[] = {
    {Py_tp_dealloc, MidiDispatcher_dealloc},
    {Py_tp_traverse, MidiDispatcher_traverse},
    {Py_tp_clear, MidiDispatcher_clear},
    {Py_tp_methods, MidiDispatcher_methods},
    {Py_tp_new, MidiDispatcher_new},
    {Py_tp_doc, "Native MIDI output dispatcher."},
    {0, NULL}
};

/* Public dispatcher type description, instantiated per Python module. */
static PyType_Spec MidiDispatcher_spec = {
    "_pyo.MidiDispatcher_base", sizeof(MidiDispatcher), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, MidiDispatcher_slots
};

PyTypeObject *PyoCreateMidiDispatcherType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MidiDispatcher_spec, NULL);
}
