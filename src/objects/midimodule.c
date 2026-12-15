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

#include "asigmodule.h"
#include "pyomodule.h"
#include "streammodule.h"
#include "servermodule.h"
#include "dummymodule.h"
#include "structmember.h"

#include <limits.h>
#include <math.h>

/* Translate checked native errors before committing Python ownership. */
static int midi_error(asig_status status)
{
    if (status == ASIG_OK)
    {
        return 0;
    }

    if (status == ASIG_OUT_OF_MEMORY)
    {
        PyErr_NoMemory();
    }
    else
    {
        PyErr_SetString(PyExc_ValueError, "Invalid MIDI configuration, parameter or source connection.");
    }

    return -1;
}

/* Reject silent narrowing of MIDI indices and integer settings. */
static int midi_integer(PyObject *value, int *result)
{
    long number = PyLong_AsLong(value);
    if (PyErr_Occurred())
    {
        return -1;
    }

    if (number < INT_MIN || number > INT_MAX)
    {
        PyErr_SetString(PyExc_OverflowError, "MIDI setting does not fit a native integer.");

        return -1;
    }

    *result = (int)number;

    return 0;
}

/* Snapshot Python breakpoints outside rendering, preserving sample-precision conversions. */
static asig_sample *midi_points(PyObject *points, int *count)
{
    if (!PyList_Check(points) || PyList_GET_SIZE(points) < 1 || PyList_GET_SIZE(points) > INT_MAX ||
        (size_t)PyList_GET_SIZE(points) > SIZE_MAX / (2 * sizeof(asig_sample)))
    {
        PyErr_SetString(PyExc_ValueError, "MidiLinseg requires a nonempty representable list of points.");

        return NULL;
    }

    PyObject *snapshot = PyList_AsTuple(points);
    if (!snapshot)
    {
        return NULL;
    }

    *count = (int)PyTuple_GET_SIZE(snapshot);
    asig_sample *storage = PyMem_Malloc((size_t)*count * 2 * sizeof(asig_sample));
    if (!storage)
    {
        Py_DECREF(snapshot);
        PyErr_NoMemory();

        return NULL;
    }

    for (int i = 0; i < *count; i++)
    {
        PyObject *point = PyTuple_GET_ITEM(snapshot, i);
        if (!PyTuple_Check(point) || PyTuple_GET_SIZE(point) < 2)
        {
            PyErr_SetString(PyExc_TypeError, "MidiLinseg points must be (time, value) tuples.");
            PyMem_Free(storage);
            Py_DECREF(snapshot);

            return NULL;
        }

        storage[i] = PyFloat_AsDouble(PyTuple_GET_ITEM(point, 0));
        if (!PyErr_Occurred())
        {
            storage[*count + i] = PyFloat_AsDouble(PyTuple_GET_ITEM(point, 1));
        }

        if (PyErr_Occurred() || !isfinite(storage[i]) || !isfinite(storage[*count + i]))
        {
            if (!PyErr_Occurred())
            {
                PyErr_SetString(PyExc_ValueError, "MidiLinseg points must contain finite numbers.");
            }

            PyMem_Free(storage);
            Py_DECREF(snapshot);

            return NULL;
        }
    }

    Py_DECREF(snapshot);

    return storage;
}

/* Python ownership and concrete native CtlScan state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PyObject *callable;
    asig_ctl_scan dsp;
} CtlScan;

static void CtlScan_on_change(void *object, int number, int value, int channel)
{
    CtlScan *self = object;
    (void)value;
    (void)channel;
    PyObject *callable = Py_NewRef(self->callable);
    PyObject *result = PyObject_CallFunction(callable, "i", number);
    Py_DECREF(callable);
    if (!result)
    {
        PyErr_Print();
    }
    else
    {
        Py_DECREF(result);
    }
}

static void CtlScan_on_print(void *object, int number, int value, int channel)
{
    (void)object;
    PySys_WriteStdout("ctl number : %i, ctl value : %i, midi channel : %i\n", number, value, channel);
}

static void CtlScan_compute_next_data_frame(CtlScan *self)
{
    Server_getMidiInput((Server *)self->server);
    asig_ctl_scan_process(&self->dsp);
}

static int CtlScan_traverse(CtlScan *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->callable);

    return 0;
}

static int CtlScan_clear(CtlScan *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_ctl_scan_destroy(&self->dsp);
    Py_CLEAR(self->callable);
    Py_CLEAR(self->server);

    return 0;
}

static void CtlScan_dealloc(CtlScan *self)
{
    pyo_GC_UNTRACK(self);
    CtlScan_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *CtlScan_getServer(CtlScan *self)
{
    GET_SERVER
}

static PyObject *CtlScan_getStream(CtlScan *self)
{
    GET_STREAM
}

static PyObject *CtlScan_play(CtlScan *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *CtlScan_stop(CtlScan *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *CtlScan_setFunction(CtlScan *self, PyObject *arg)
{
    if (!PyCallable_Check(arg))
    {
        PyErr_SetString(PyExc_TypeError, "The callable attribute must be a valid Python function.");

        return NULL;
    }

    Py_XSETREF(self->callable, Py_NewRef(arg));
    Py_RETURN_NONE;
}

static PyObject *CtlScan_reset(CtlScan *self)
{
    asig_ctl_scan_reset(&self->dsp);
    Py_RETURN_NONE;
}

static PyObject *CtlScan_setToprint(CtlScan *self, PyObject *arg)
{
    int value;
    if (midi_integer(arg, &value) < 0)
    {
        return NULL;
    }

    asig_ctl_scan_set_toprint(&self->dsp, value);
    Py_RETURN_NONE;
}

static PyObject *CtlScan_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *callable;
    int toprint = 1;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"callable", "toprint", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &callable, &toprint))
    {
        return NULL;
    }

    if (!PyCallable_Check(callable))
    {
        PyErr_SetString(PyExc_TypeError, "A valid MIDI callback is required.");

        return NULL;
    }

    CtlScan *self = (CtlScan *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->callable = Py_NewRef(callable);
    asig_status status = asig_ctl_scan_init_from_server(
        &self->dsp,
        server,
        Server_getMidiInput((Server *)self->server),
        CtlScan_on_change,
        CtlScan_on_print,
        self,
        toprint,
        NULL
    );
    if (midi_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(CtlScan_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    asig_object_play(&self->dsp.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Immutable Python binding identities. */
static PyMemberDef CtlScan_members[] = {
    {"server", T_OBJECT_EX, offsetof(CtlScan, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(CtlScan, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling, MIDI and arithmetic methods. */
static PyMethodDef CtlScan_methods[] =
{
    {"getServer", (PyCFunction)CtlScan_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)CtlScan_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)CtlScan_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)CtlScan_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"reset", (PyCFunction)CtlScan_reset, METH_NOARGS, "Resets the scanned number."},
    {"setFunction", (PyCFunction)CtlScan_setFunction, METH_O, "Sets the function to be called."},
    {"setToprint", (PyCFunction)CtlScan_setToprint, METH_O, "If True, print values to the console."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, properties and arithmetic slots. */
static PyType_Slot CtlScanType_slots[] = {
    {Py_tp_dealloc, CtlScan_dealloc},
    {Py_tp_doc, "CtlScan objects. Retreive controller numbers from a Midi input."},
    {Py_tp_traverse, CtlScan_traverse},
    {Py_tp_clear, CtlScan_clear},
    {Py_tp_methods, CtlScan_methods},
    {Py_tp_members, CtlScan_members},
    {Py_tp_new, CtlScan_new},
    {0, NULL}
};

/* Public extension type identity. */
static PyType_Spec CtlScanType_spec =
{
    "_pyo.CtlScan_base",
    sizeof(CtlScan),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    CtlScanType_slots
};

PyTypeObject *PyoCreateCtlScanType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &CtlScanType_spec, NULL);
}

/* Python ownership and concrete native CtlScan2 state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PyObject *callable;
    asig_ctl_scan2 dsp;
} CtlScan2;

static void CtlScan2_on_change(void *object, int number, int value, int channel)
{
    CtlScan2 *self = object;
    (void)value;
    PyObject *callable = Py_NewRef(self->callable);
    PyObject *result = PyObject_CallFunction(callable, "ii", number, channel);
    Py_DECREF(callable);
    if (!result)
    {
        PyErr_Print();
    }
    else
    {
        Py_DECREF(result);
    }
}

static void CtlScan2_on_print(void *object, int number, int value, int channel)
{
    (void)object;
    PySys_WriteStdout("ctl number : %i, ctl value : %i, midi channel : %i\n", number, value, channel);
}

static void CtlScan2_compute_next_data_frame(CtlScan2 *self)
{
    Server_getMidiInput((Server *)self->server);
    asig_ctl_scan2_process(&self->dsp);
}

static int CtlScan2_traverse(CtlScan2 *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->callable);

    return 0;
}

static int CtlScan2_clear(CtlScan2 *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_ctl_scan2_destroy(&self->dsp);
    Py_CLEAR(self->callable);
    Py_CLEAR(self->server);

    return 0;
}

static void CtlScan2_dealloc(CtlScan2 *self)
{
    pyo_GC_UNTRACK(self);
    CtlScan2_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *CtlScan2_getServer(CtlScan2 *self)
{
    GET_SERVER
}

static PyObject *CtlScan2_getStream(CtlScan2 *self)
{
    GET_STREAM
}

static PyObject *CtlScan2_play(CtlScan2 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *CtlScan2_stop(CtlScan2 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *CtlScan2_setFunction(CtlScan2 *self, PyObject *arg)
{
    if (!PyCallable_Check(arg))
    {
        PyErr_SetString(PyExc_TypeError, "The callable attribute must be a valid Python function.");

        return NULL;
    }

    Py_XSETREF(self->callable, Py_NewRef(arg));
    Py_RETURN_NONE;
}

static PyObject *CtlScan2_reset(CtlScan2 *self)
{
    asig_ctl_scan2_reset(&self->dsp);
    Py_RETURN_NONE;
}

static PyObject *CtlScan2_setToprint(CtlScan2 *self, PyObject *arg)
{
    int value;
    if (midi_integer(arg, &value) < 0)
    {
        return NULL;
    }

    asig_ctl_scan2_set_toprint(&self->dsp, value);
    Py_RETURN_NONE;
}

static PyObject *CtlScan2_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *callable;
    int toprint = 1;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"callable", "toprint", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &callable, &toprint))
    {
        return NULL;
    }

    if (!PyCallable_Check(callable))
    {
        PyErr_SetString(PyExc_TypeError, "A valid MIDI callback is required.");

        return NULL;
    }

    CtlScan2 *self = (CtlScan2 *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->callable = Py_NewRef(callable);
    asig_status status = asig_ctl_scan2_init_from_server(
        &self->dsp,
        server,
        Server_getMidiInput((Server *)self->server),
        CtlScan2_on_change,
        CtlScan2_on_print,
        self,
        toprint,
        NULL
    );
    if (midi_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(CtlScan2_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    asig_object_play(&self->dsp.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Immutable Python binding identities. */
static PyMemberDef CtlScan2_members[] = {
    {"server", T_OBJECT_EX, offsetof(CtlScan2, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(CtlScan2, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling, MIDI and arithmetic methods. */
static PyMethodDef CtlScan2_methods[] =
{
    {"getServer", (PyCFunction)CtlScan2_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)CtlScan2_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)CtlScan2_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)CtlScan2_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"reset", (PyCFunction)CtlScan2_reset, METH_NOARGS, "Reset scanned numbers."},
    {"setFunction", (PyCFunction)CtlScan2_setFunction, METH_O, "Sets the function to be called."},
    {"setToprint", (PyCFunction)CtlScan2_setToprint, METH_O, "If True, print values to the console."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, properties and arithmetic slots. */
static PyType_Slot CtlScan2Type_slots[] = {
    {Py_tp_dealloc, CtlScan2_dealloc},
    {Py_tp_doc, "CtlScan2 objects. Retreive midi channel and controller numbers from a midi input."},
    {Py_tp_traverse, CtlScan2_traverse},
    {Py_tp_clear, CtlScan2_clear},
    {Py_tp_methods, CtlScan2_methods},
    {Py_tp_members, CtlScan2_members},
    {Py_tp_new, CtlScan2_new},
    {0, NULL}
};

/* Public extension type identity. */
static PyType_Spec CtlScan2Type_spec =
{
    "_pyo.CtlScan2_base",
    sizeof(CtlScan2),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    CtlScan2Type_slots
};

PyTypeObject *PyoCreateCtlScan2Type(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &CtlScan2Type_spec, NULL);
}

/* Python ownership and concrete native Midictl state. */
typedef struct
{
    asig_audio_HEAD
    asig_midictl dsp;
} Midictl;

static void Midictl_compute_next_data_frame(Midictl *self)
{
    Server_getMidiInput((Server *)self->server);
    asig_midictl_process(&self->dsp);
}

static int Midictl_traverse(Midictl *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Midictl_clear(Midictl *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_midictl_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Midictl_dealloc(Midictl *self)
{
    pyo_GC_UNTRACK(self);
    Midictl_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Midictl_getServer(Midictl *self)
{
    GET_SERVER
}

static PyObject *Midictl_getStream(Midictl *self)
{
    GET_STREAM
}

static PyObject *Midictl_setMul(Midictl *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Midictl_setAdd(Midictl *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Midictl_setDiv(Midictl *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Midictl_setSub(Midictl *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Midictl_multiply(Midictl *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Midictl_add(Midictl *self, PyObject *arg)
{
    ADD
}

static PyObject *Midictl_sub(Midictl *self, PyObject *arg)
{
    SUB
}

static PyObject *Midictl_div(Midictl *self, PyObject *arg)
{
    DIV
}

static PyObject *Midictl_inplace_multiply(Midictl *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Midictl_inplace_add(Midictl *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Midictl_inplace_sub(Midictl *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Midictl_inplace_div(Midictl *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Midictl_get_mul(Midictl *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Midictl_set_mul(Midictl *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Midictl_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Midictl_get_add(Midictl *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Midictl_set_add(Midictl *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Midictl_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Midictl_play(Midictl *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Midictl_stop(Midictl *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Midictl_setValue(Midictl *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (midi_error(asig_midictl_set_value(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Midictl_get_value(Midictl *self, void *closure)
{
    (void)closure;

    return PyFloat_FromDouble(self->dsp.value);
}

static int Midictl_set_value(Midictl *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = Midictl_setValue(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Midictl_setMinScale(Midictl *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (midi_error(asig_midictl_set_min_scale(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Midictl_get_min_scale(Midictl *self, void *closure)
{
    (void)closure;

    return PyFloat_FromDouble(self->dsp.min_scale);
}

static int Midictl_set_min_scale(Midictl *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = Midictl_setMinScale(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Midictl_setMaxScale(Midictl *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (midi_error(asig_midictl_set_max_scale(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Midictl_get_max_scale(Midictl *self, void *closure)
{
    (void)closure;

    return PyFloat_FromDouble(self->dsp.max_scale);
}

static int Midictl_set_max_scale(Midictl *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = Midictl_setMaxScale(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Midictl_setCtlNumber(Midictl *self, PyObject *arg)
{
    int value;
    if (midi_integer(arg, &value) < 0)
    {
        return NULL;
    }

    if (midi_error(asig_midictl_set_ctl_number(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Midictl_get_ctl_number(Midictl *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.ctl_number);
}

static int Midictl_set_ctl_number(Midictl *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = Midictl_setCtlNumber(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Midictl_setChannel(Midictl *self, PyObject *arg)
{
    int value;
    if (midi_integer(arg, &value) < 0)
    {
        return NULL;
    }

    if (midi_error(asig_midictl_set_channel(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Midictl_get_channel(Midictl *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.channel);
}

static int Midictl_set_channel(Midictl *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = Midictl_setChannel(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Midictl_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    int ctlnumber, channel = 0;
    MYFLT minscale = 0, maxscale = 1, value = 0;
    PyObject *mul = NULL, *add = NULL;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"ctlnumber", "minscale", "maxscale", "init", "channel", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        TYPE_I_FFFIOO,
        keywords,
        &ctlnumber,
        &minscale,
        &maxscale,
        &value,
        &channel,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Midictl *self = (Midictl *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    asig_status status = asig_midictl_init_from_server(
        &self->dsp,
        server,
        Server_getMidiInput((Server *)self->server),
        ctlnumber,
        minscale,
        maxscale,
        value,
        channel,
        NULL
    );
    if (midi_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Midictl_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (mul)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMul", mul);
    }

    if (add)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAdd", add);
    }

    asig_object_play(&self->dsp.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Native-backed checked configuration and source properties. */
static PyGetSetDef Midictl_getset[] = {
    {"value", (getter)Midictl_get_value, (setter)Midictl_set_value, NULL, NULL},
    {"min_scale", (getter)Midictl_get_min_scale, (setter)Midictl_set_min_scale, NULL, NULL},
    {"max_scale", (getter)Midictl_get_max_scale, (setter)Midictl_set_max_scale, NULL, NULL},
    {"ctl_number", (getter)Midictl_get_ctl_number, (setter)Midictl_set_ctl_number, NULL, NULL},
    {"channel", (getter)Midictl_get_channel, (setter)Midictl_set_channel, NULL, NULL},
    {"mul", (getter)Midictl_get_mul, (setter)Midictl_set_mul, NULL, NULL},
    {"add", (getter)Midictl_get_add, (setter)Midictl_set_add, NULL, NULL},
    {NULL}
};

/* Immutable Python binding identities. */
static PyMemberDef Midictl_members[] = {
    {"server", T_OBJECT_EX, offsetof(Midictl, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Midictl, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling, MIDI and arithmetic methods. */
static PyMethodDef Midictl_methods[] =
{
    {"getServer", (PyCFunction)Midictl_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Midictl_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Midictl_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Midictl_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setValue", (PyCFunction)Midictl_setValue, METH_O, "Resets audio stream to value in argument."},
    {"setMinScale", (PyCFunction)Midictl_setMinScale, METH_O, "Sets the minimum value of scaling."},
    {"setMaxScale", (PyCFunction)Midictl_setMaxScale, METH_O, "Sets the maximum value of scaling."},
    {"setCtlNumber", (PyCFunction)Midictl_setCtlNumber, METH_O, "Sets the controller number."},
    {"setChannel", (PyCFunction)Midictl_setChannel, METH_O, "Sets the midi channel."},
    {"setMul", (PyCFunction)Midictl_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Midictl_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Midictl_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Midictl_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, properties and arithmetic slots. */
static PyType_Slot MidictlType_slots[] = {
    {Py_tp_dealloc, Midictl_dealloc},
    {Py_tp_doc, "Midictl objects. Retreive audio from an input channel."},
    {Py_tp_traverse, Midictl_traverse},
    {Py_tp_clear, Midictl_clear},
    {Py_tp_methods, Midictl_methods},
    {Py_tp_members, Midictl_members},
    {Py_tp_getset, Midictl_getset},
    {Py_tp_new, Midictl_new},
    {Py_nb_add, Midictl_add},
    {Py_nb_subtract, Midictl_sub},
    {Py_nb_multiply, Midictl_multiply},
    {Py_nb_true_divide, Midictl_div},
    {Py_nb_inplace_add, Midictl_inplace_add},
    {Py_nb_inplace_subtract, Midictl_inplace_sub},
    {Py_nb_inplace_multiply, Midictl_inplace_multiply},
    {Py_nb_inplace_true_divide, Midictl_inplace_div},
    {0, NULL}
};

/* Public extension type identity. */
static PyType_Spec MidictlType_spec =
{
    "_pyo.Midictl_base",
    sizeof(Midictl),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MidictlType_slots
};

PyTypeObject *PyoCreateMidictlType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MidictlType_spec, NULL);
}

/* Python ownership and concrete native Bendin state. */
typedef struct
{
    asig_audio_HEAD
    asig_bendin dsp;
} Bendin;

static void Bendin_compute_next_data_frame(Bendin *self)
{
    Server_getMidiInput((Server *)self->server);
    asig_bendin_process(&self->dsp);
}

static int Bendin_traverse(Bendin *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Bendin_clear(Bendin *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_bendin_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Bendin_dealloc(Bendin *self)
{
    pyo_GC_UNTRACK(self);
    Bendin_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Bendin_getServer(Bendin *self)
{
    GET_SERVER
}

static PyObject *Bendin_getStream(Bendin *self)
{
    GET_STREAM
}

static PyObject *Bendin_setMul(Bendin *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Bendin_setAdd(Bendin *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Bendin_setDiv(Bendin *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Bendin_setSub(Bendin *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Bendin_multiply(Bendin *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Bendin_add(Bendin *self, PyObject *arg)
{
    ADD
}

static PyObject *Bendin_sub(Bendin *self, PyObject *arg)
{
    SUB
}

static PyObject *Bendin_div(Bendin *self, PyObject *arg)
{
    DIV
}

static PyObject *Bendin_inplace_multiply(Bendin *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Bendin_inplace_add(Bendin *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Bendin_inplace_sub(Bendin *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Bendin_inplace_div(Bendin *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Bendin_get_mul(Bendin *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Bendin_set_mul(Bendin *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Bendin_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Bendin_get_add(Bendin *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Bendin_set_add(Bendin *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Bendin_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Bendin_play(Bendin *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Bendin_stop(Bendin *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Bendin_setBrange(Bendin *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (midi_error(asig_bendin_set_brange(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Bendin_get_brange(Bendin *self, void *closure)
{
    (void)closure;

    return PyFloat_FromDouble(self->dsp.range);
}

static int Bendin_set_brange(Bendin *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = Bendin_setBrange(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Bendin_setScale(Bendin *self, PyObject *arg)
{
    int value;
    if (midi_integer(arg, &value) < 0)
    {
        return NULL;
    }

    if (midi_error(asig_bendin_set_scale(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Bendin_get_scale(Bendin *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.scale);
}

static int Bendin_set_scale(Bendin *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = Bendin_setScale(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Bendin_setChannel(Bendin *self, PyObject *arg)
{
    int value;
    if (midi_integer(arg, &value) < 0)
    {
        return NULL;
    }

    if (midi_error(asig_bendin_set_channel(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Bendin_get_channel(Bendin *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.channel);
}

static int Bendin_set_channel(Bendin *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = Bendin_setChannel(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Bendin_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    MYFLT brange = 2;
    int scale = 0, channel = 0;
    PyObject *mul = NULL, *add = NULL;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"brange", "scale", "channel", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE__FIIOO, keywords, &brange, &scale, &channel, &mul, &add))
    {
        return NULL;
    }

    Bendin *self = (Bendin *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    asig_status status = asig_bendin_init_from_server(
        &self->dsp,
        server,
        Server_getMidiInput((Server *)self->server),
        brange,
        scale,
        channel,
        NULL
    );
    if (midi_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Bendin_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (mul)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMul", mul);
    }

    if (add)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAdd", add);
    }

    asig_object_play(&self->dsp.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Native-backed checked configuration and source properties. */
static PyGetSetDef Bendin_getset[] = {
    {"brange", (getter)Bendin_get_brange, (setter)Bendin_set_brange, NULL, NULL},
    {"scale", (getter)Bendin_get_scale, (setter)Bendin_set_scale, NULL, NULL},
    {"channel", (getter)Bendin_get_channel, (setter)Bendin_set_channel, NULL, NULL},
    {"mul", (getter)Bendin_get_mul, (setter)Bendin_set_mul, NULL, NULL},
    {"add", (getter)Bendin_get_add, (setter)Bendin_set_add, NULL, NULL},
    {NULL}
};

/* Immutable Python binding identities. */
static PyMemberDef Bendin_members[] = {
    {"server", T_OBJECT_EX, offsetof(Bendin, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Bendin, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling, MIDI and arithmetic methods. */
static PyMethodDef Bendin_methods[] =
{
    {"getServer", (PyCFunction)Bendin_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Bendin_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Bendin_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Bendin_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setBrange", (PyCFunction)Bendin_setBrange, METH_O, "Sets the bending bipolar range."},
    {"setScale", (PyCFunction)Bendin_setScale, METH_O, "Sets the output type, midi vs transpo."},
    {"setChannel", (PyCFunction)Bendin_setChannel, METH_O, "Sets the midi channel."},
    {"setMul", (PyCFunction)Bendin_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Bendin_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Bendin_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Bendin_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, properties and arithmetic slots. */
static PyType_Slot BendinType_slots[] = {
    {Py_tp_dealloc, Bendin_dealloc},
    {Py_tp_doc, "Bendin objects. Retreive audio from an input channel."},
    {Py_tp_traverse, Bendin_traverse},
    {Py_tp_clear, Bendin_clear},
    {Py_tp_methods, Bendin_methods},
    {Py_tp_members, Bendin_members},
    {Py_tp_getset, Bendin_getset},
    {Py_tp_new, Bendin_new},
    {Py_nb_add, Bendin_add},
    {Py_nb_subtract, Bendin_sub},
    {Py_nb_multiply, Bendin_multiply},
    {Py_nb_true_divide, Bendin_div},
    {Py_nb_inplace_add, Bendin_inplace_add},
    {Py_nb_inplace_subtract, Bendin_inplace_sub},
    {Py_nb_inplace_multiply, Bendin_inplace_multiply},
    {Py_nb_inplace_true_divide, Bendin_inplace_div},
    {0, NULL}
};

/* Public extension type identity. */
static PyType_Spec BendinType_spec =
{
    "_pyo.Bendin_base",
    sizeof(Bendin),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    BendinType_slots
};

PyTypeObject *PyoCreateBendinType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &BendinType_spec, NULL);
}

/* Python ownership and concrete native Touchin state. */
typedef struct
{
    asig_audio_HEAD
    asig_touchin dsp;
} Touchin;

static void Touchin_compute_next_data_frame(Touchin *self)
{
    Server_getMidiInput((Server *)self->server);
    asig_touchin_process(&self->dsp);
}

static int Touchin_traverse(Touchin *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Touchin_clear(Touchin *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_touchin_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Touchin_dealloc(Touchin *self)
{
    pyo_GC_UNTRACK(self);
    Touchin_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Touchin_getServer(Touchin *self)
{
    GET_SERVER
}

static PyObject *Touchin_getStream(Touchin *self)
{
    GET_STREAM
}

static PyObject *Touchin_setMul(Touchin *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Touchin_setAdd(Touchin *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Touchin_setDiv(Touchin *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Touchin_setSub(Touchin *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Touchin_multiply(Touchin *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Touchin_add(Touchin *self, PyObject *arg)
{
    ADD
}

static PyObject *Touchin_sub(Touchin *self, PyObject *arg)
{
    SUB
}

static PyObject *Touchin_div(Touchin *self, PyObject *arg)
{
    DIV
}

static PyObject *Touchin_inplace_multiply(Touchin *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Touchin_inplace_add(Touchin *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Touchin_inplace_sub(Touchin *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Touchin_inplace_div(Touchin *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Touchin_get_mul(Touchin *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Touchin_set_mul(Touchin *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Touchin_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Touchin_get_add(Touchin *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Touchin_set_add(Touchin *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Touchin_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Touchin_play(Touchin *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Touchin_stop(Touchin *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Touchin_setMinScale(Touchin *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (midi_error(asig_touchin_set_min_scale(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Touchin_get_min_scale(Touchin *self, void *closure)
{
    (void)closure;

    return PyFloat_FromDouble(self->dsp.min_scale);
}

static int Touchin_set_min_scale(Touchin *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = Touchin_setMinScale(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Touchin_setMaxScale(Touchin *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (midi_error(asig_touchin_set_max_scale(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Touchin_get_max_scale(Touchin *self, void *closure)
{
    (void)closure;

    return PyFloat_FromDouble(self->dsp.max_scale);
}

static int Touchin_set_max_scale(Touchin *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = Touchin_setMaxScale(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Touchin_setChannel(Touchin *self, PyObject *arg)
{
    int value;
    if (midi_integer(arg, &value) < 0)
    {
        return NULL;
    }

    if (midi_error(asig_touchin_set_channel(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Touchin_get_channel(Touchin *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.channel);
}

static int Touchin_set_channel(Touchin *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = Touchin_setChannel(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Touchin_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    MYFLT minscale = 0, maxscale = 1, value = 0;
    int channel = 0;
    PyObject *mul = NULL, *add = NULL;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"minscale", "maxscale", "init", "channel", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        TYPE__FFFIOO,
        keywords,
        &minscale,
        &maxscale,
        &value,
        &channel,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Touchin *self = (Touchin *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    asig_status status = asig_touchin_init_from_server(
        &self->dsp,
        server,
        Server_getMidiInput((Server *)self->server),
        minscale,
        maxscale,
        value,
        channel,
        NULL
    );
    if (midi_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Touchin_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (mul)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMul", mul);
    }

    if (add)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAdd", add);
    }

    asig_object_play(&self->dsp.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Native-backed checked configuration and source properties. */
static PyGetSetDef Touchin_getset[] = {
    {"min_scale", (getter)Touchin_get_min_scale, (setter)Touchin_set_min_scale, NULL, NULL},
    {"max_scale", (getter)Touchin_get_max_scale, (setter)Touchin_set_max_scale, NULL, NULL},
    {"channel", (getter)Touchin_get_channel, (setter)Touchin_set_channel, NULL, NULL},
    {"mul", (getter)Touchin_get_mul, (setter)Touchin_set_mul, NULL, NULL},
    {"add", (getter)Touchin_get_add, (setter)Touchin_set_add, NULL, NULL},
    {NULL}
};

/* Immutable Python binding identities. */
static PyMemberDef Touchin_members[] = {
    {"server", T_OBJECT_EX, offsetof(Touchin, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Touchin, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling, MIDI and arithmetic methods. */
static PyMethodDef Touchin_methods[] =
{
    {"getServer", (PyCFunction)Touchin_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Touchin_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Touchin_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Touchin_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMinScale", (PyCFunction)Touchin_setMinScale, METH_O, "Sets the minimum value of scaling."},
    {"setMaxScale", (PyCFunction)Touchin_setMaxScale, METH_O, "Sets the maximum value of scaling."},
    {"setChannel", (PyCFunction)Touchin_setChannel, METH_O, "Sets the midi channel."},
    {"setMul", (PyCFunction)Touchin_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Touchin_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Touchin_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Touchin_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, properties and arithmetic slots. */
static PyType_Slot TouchinType_slots[] = {
    {Py_tp_dealloc, Touchin_dealloc},
    {Py_tp_doc, "Touchin objects. Retrieve the signal of an aftertouch midi controller."},
    {Py_tp_traverse, Touchin_traverse},
    {Py_tp_clear, Touchin_clear},
    {Py_tp_methods, Touchin_methods},
    {Py_tp_members, Touchin_members},
    {Py_tp_getset, Touchin_getset},
    {Py_tp_new, Touchin_new},
    {Py_nb_add, Touchin_add},
    {Py_nb_subtract, Touchin_sub},
    {Py_nb_multiply, Touchin_multiply},
    {Py_nb_true_divide, Touchin_div},
    {Py_nb_inplace_add, Touchin_inplace_add},
    {Py_nb_inplace_subtract, Touchin_inplace_sub},
    {Py_nb_inplace_multiply, Touchin_inplace_multiply},
    {Py_nb_inplace_true_divide, Touchin_inplace_div},
    {0, NULL}
};

/* Public extension type identity. */
static PyType_Spec TouchinType_spec =
{
    "_pyo.Touchin_base",
    sizeof(Touchin),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TouchinType_slots
};

PyTypeObject *PyoCreateTouchinType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TouchinType_spec, NULL);
}

/* Python ownership and concrete native Programin state. */
typedef struct
{
    asig_audio_HEAD
    asig_programin dsp;
} Programin;

static void Programin_compute_next_data_frame(Programin *self)
{
    Server_getMidiInput((Server *)self->server);
    asig_programin_process(&self->dsp);
}

static int Programin_traverse(Programin *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Programin_clear(Programin *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_programin_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Programin_dealloc(Programin *self)
{
    pyo_GC_UNTRACK(self);
    Programin_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Programin_getServer(Programin *self)
{
    GET_SERVER
}

static PyObject *Programin_getStream(Programin *self)
{
    GET_STREAM
}

static PyObject *Programin_setMul(Programin *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Programin_setAdd(Programin *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Programin_setDiv(Programin *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Programin_setSub(Programin *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Programin_multiply(Programin *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Programin_add(Programin *self, PyObject *arg)
{
    ADD
}

static PyObject *Programin_sub(Programin *self, PyObject *arg)
{
    SUB
}

static PyObject *Programin_div(Programin *self, PyObject *arg)
{
    DIV
}

static PyObject *Programin_inplace_multiply(Programin *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Programin_inplace_add(Programin *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Programin_inplace_sub(Programin *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Programin_inplace_div(Programin *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Programin_get_mul(Programin *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Programin_set_mul(Programin *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Programin_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Programin_get_add(Programin *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Programin_set_add(Programin *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Programin_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Programin_play(Programin *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Programin_stop(Programin *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Programin_setChannel(Programin *self, PyObject *arg)
{
    int value;
    if (midi_integer(arg, &value) < 0)
    {
        return NULL;
    }

    if (midi_error(asig_programin_set_channel(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Programin_get_channel(Programin *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.channel);
}

static int Programin_set_channel(Programin *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = Programin_setChannel(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Programin_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    int channel = 0;
    PyObject *mul = NULL, *add = NULL;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"channel", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "|iOO", keywords, &channel, &mul, &add))
    {
        return NULL;
    }

    Programin *self = (Programin *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    asig_status status = asig_programin_init_from_server(
        &self->dsp,
        server,
        Server_getMidiInput((Server *)self->server),
        channel,
        NULL
    );
    if (midi_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Programin_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (mul)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMul", mul);
    }

    if (add)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAdd", add);
    }

    asig_object_play(&self->dsp.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Native-backed checked configuration and source properties. */
static PyGetSetDef Programin_getset[] = {
    {"channel", (getter)Programin_get_channel, (setter)Programin_set_channel, NULL, NULL},
    {"mul", (getter)Programin_get_mul, (setter)Programin_set_mul, NULL, NULL},
    {"add", (getter)Programin_get_add, (setter)Programin_set_add, NULL, NULL},
    {NULL}
};

/* Immutable Python binding identities. */
static PyMemberDef Programin_members[] = {
    {"server", T_OBJECT_EX, offsetof(Programin, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Programin, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling, MIDI and arithmetic methods. */
static PyMethodDef Programin_methods[] =
{
    {"getServer", (PyCFunction)Programin_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Programin_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Programin_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Programin_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setChannel", (PyCFunction)Programin_setChannel, METH_O, "Sets the midi channel."},
    {"setMul", (PyCFunction)Programin_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Programin_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Programin_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Programin_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, properties and arithmetic slots. */
static PyType_Slot PrograminType_slots[] = {
    {Py_tp_dealloc, Programin_dealloc},
    {Py_tp_doc, "Programin objects. Retrieve the signal of a program change midi controller."},
    {Py_tp_traverse, Programin_traverse},
    {Py_tp_clear, Programin_clear},
    {Py_tp_methods, Programin_methods},
    {Py_tp_members, Programin_members},
    {Py_tp_getset, Programin_getset},
    {Py_tp_new, Programin_new},
    {Py_nb_add, Programin_add},
    {Py_nb_subtract, Programin_sub},
    {Py_nb_multiply, Programin_multiply},
    {Py_nb_true_divide, Programin_div},
    {Py_nb_inplace_add, Programin_inplace_add},
    {Py_nb_inplace_subtract, Programin_inplace_sub},
    {Py_nb_inplace_multiply, Programin_inplace_multiply},
    {Py_nb_inplace_true_divide, Programin_inplace_div},
    {0, NULL}
};

/* Public extension type identity. */
static PyType_Spec PrograminType_spec =
{
    "_pyo.Programin_base",
    sizeof(Programin),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    PrograminType_slots
};

PyTypeObject *PyoCreatePrograminType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &PrograminType_spec, NULL);
}

/* Python ownership and concrete native MidiNote state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    asig_midi_note dsp;
} MidiNote;

static void MidiNote_compute_next_data_frame(MidiNote *self)
{
    Server_getMidiInput((Server *)self->server);
    asig_midi_note_process(&self->dsp);
}

static int MidiNote_traverse(MidiNote *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);

    return 0;
}

static int MidiNote_clear(MidiNote *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_midi_note_destroy(&self->dsp);
    Py_CLEAR(self->server);

    return 0;
}

static void MidiNote_dealloc(MidiNote *self)
{
    pyo_GC_UNTRACK(self);
    MidiNote_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *MidiNote_getServer(MidiNote *self)
{
    GET_SERVER
}

static PyObject *MidiNote_getStream(MidiNote *self)
{
    GET_STREAM
}

static PyObject *MidiNote_play(MidiNote *self, PyObject *args, PyObject *kwds)
{
    return Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );
}

static PyObject *MidiNote_stop(MidiNote *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *MidiNote_setScale(MidiNote *self, PyObject *arg)
{
    int value;
    if (midi_integer(arg, &value) < 0)
    {
        return NULL;
    }

    if (midi_error(asig_midi_note_set_scale(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiNote_get_scale(MidiNote *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.scale);
}

static int MidiNote_set_scale(MidiNote *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = MidiNote_setScale(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiNote_setFirst(MidiNote *self, PyObject *arg)
{
    int value;
    if (midi_integer(arg, &value) < 0)
    {
        return NULL;
    }

    if (midi_error(asig_midi_note_set_first(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiNote_get_first(MidiNote *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.first);
}

static int MidiNote_set_first(MidiNote *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = MidiNote_setFirst(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiNote_setLast(MidiNote *self, PyObject *arg)
{
    int value;
    if (midi_integer(arg, &value) < 0)
    {
        return NULL;
    }

    if (midi_error(asig_midi_note_set_last(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiNote_get_last(MidiNote *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.last);
}

static int MidiNote_set_last(MidiNote *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = MidiNote_setLast(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiNote_setChannel(MidiNote *self, PyObject *arg)
{
    int value;
    if (midi_integer(arg, &value) < 0)
    {
        return NULL;
    }

    if (midi_error(asig_midi_note_set_channel(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiNote_get_channel(MidiNote *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.channel);
}

static int MidiNote_set_channel(MidiNote *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = MidiNote_setChannel(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiNote_setCentralKey(MidiNote *self, PyObject *arg)
{
    int value;
    if (midi_integer(arg, &value) < 0)
    {
        return NULL;
    }

    if (midi_error(asig_midi_note_set_central_key(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiNote_get_central_key(MidiNote *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.central_key);
}

static int MidiNote_set_central_key(MidiNote *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = MidiNote_setCentralKey(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiNote_setStealing(MidiNote *self, PyObject *arg)
{
    int value;
    if (midi_integer(arg, &value) < 0)
    {
        return NULL;
    }

    if (midi_error(asig_midi_note_set_stealing(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiNote_get_stealing(MidiNote *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.stealing);
}

static int MidiNote_set_stealing(MidiNote *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = MidiNote_setStealing(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiNote_setHoldmode(MidiNote *self, PyObject *arg)
{
    int value;
    if (midi_integer(arg, &value) < 0)
    {
        return NULL;
    }

    if (midi_error(asig_midi_note_set_holdmode(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiNote_get_holdmode(MidiNote *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.hold_mode);
}

static int MidiNote_set_holdmode(MidiNote *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = MidiNote_setHoldmode(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiNote_setFirstVelocity(MidiNote *self, PyObject *arg)
{
    int value;
    if (midi_integer(arg, &value) < 0)
    {
        return NULL;
    }

    if (midi_error(asig_midi_note_set_first_velocity(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiNote_get_first_velocity(MidiNote *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.first_velocity);
}

static int MidiNote_set_first_velocity(MidiNote *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = MidiNote_setFirstVelocity(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiNote_setLastVelocity(MidiNote *self, PyObject *arg)
{
    int value;
    if (midi_integer(arg, &value) < 0)
    {
        return NULL;
    }

    if (midi_error(asig_midi_note_set_last_velocity(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiNote_get_last_velocity(MidiNote *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.last_velocity);
}

static int MidiNote_set_last_velocity(MidiNote *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = MidiNote_setLastVelocity(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiNote_sendAllNotesOff(MidiNote *self)
{
    Server_getMidiInput((Server *)self->server);
    asig_midi_note_all_notes_off(&self->dsp, -1);
    Py_RETURN_NONE;
}

static PyObject *MidiNote_addMidiEvent(MidiNote *self, PyObject *args)
{
    int pitch, velocity;
    if (!PyArg_ParseTuple(args, "ii", &pitch, &velocity) ||
        midi_error(asig_midi_note_add_event(&self->dsp, pitch, velocity)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiNote_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    int voices = 10, scale = 0, first = 0, last = 127, channel = 0;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"voices", "scale", "first", "last", "channel", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "|iiiii", keywords, &voices, &scale, &first, &last, &channel))
    {
        return NULL;
    }

    MidiNote *self = (MidiNote *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    asig_status status = asig_midi_note_init_from_server(
        &self->dsp,
        server,
        Server_getMidiInput((Server *)self->server),
        voices,
        scale,
        first,
        last,
        channel,
        NULL
    );
    if (midi_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MidiNote_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    asig_stream_start(&self->dsp.base.stream, 0, 0, 0, 0);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Native-backed checked configuration and source properties. */
static PyGetSetDef MidiNote_getset[] = {
    {"scale", (getter)MidiNote_get_scale, (setter)MidiNote_set_scale, NULL, NULL},
    {"first", (getter)MidiNote_get_first, (setter)MidiNote_set_first, NULL, NULL},
    {"last", (getter)MidiNote_get_last, (setter)MidiNote_set_last, NULL, NULL},
    {"channel", (getter)MidiNote_get_channel, (setter)MidiNote_set_channel, NULL, NULL},
    {"central_key", (getter)MidiNote_get_central_key, (setter)MidiNote_set_central_key, NULL, NULL},
    {"stealing", (getter)MidiNote_get_stealing, (setter)MidiNote_set_stealing, NULL, NULL},
    {"holdmode", (getter)MidiNote_get_holdmode, (setter)MidiNote_set_holdmode, NULL, NULL},
    {"first_velocity", (getter)MidiNote_get_first_velocity, (setter)MidiNote_set_first_velocity, NULL, NULL},
    {"last_velocity", (getter)MidiNote_get_last_velocity, (setter)MidiNote_set_last_velocity, NULL, NULL},
    {NULL}
};

/* Immutable Python binding identities. */
static PyMemberDef MidiNote_members[] = {
    {"server", T_OBJECT_EX, offsetof(MidiNote, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(MidiNote, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling, MIDI and arithmetic methods. */
static PyMethodDef MidiNote_methods[] =
{
    {"getServer", (PyCFunction)MidiNote_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)MidiNote_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)MidiNote_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)MidiNote_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setScale", (PyCFunction)MidiNote_setScale, METH_O, "Sets the scale factor."},
    {"setFirst", (PyCFunction)MidiNote_setFirst, METH_O, "Sets the lowest midi note."},
    {"setLast", (PyCFunction)MidiNote_setLast, METH_O, "Sets the highest midi note."},
    {"setChannel", (PyCFunction)MidiNote_setChannel, METH_O, "Sets the midi channel."},
    {"setCentralKey", (PyCFunction)MidiNote_setCentralKey, METH_O, "Sets the midi key where there is no transposition."},
    {"setStealing", (PyCFunction)MidiNote_setStealing, METH_O, "Sets the stealing mode."},
    {"setHoldmode", (PyCFunction)MidiNote_setHoldmode, METH_O, "Sets the key hold mode."},
    {"setFirstVelocity", (PyCFunction)MidiNote_setFirstVelocity, METH_O, "Sets the lowest midi velocity."},
    {"setLastVelocity", (PyCFunction)MidiNote_setLastVelocity, METH_O, "Sets the highest midi velocity."},
    {"sendAllNotesOff", (PyCFunction)MidiNote_sendAllNotesOff, METH_NOARGS, "Sends all notes off event."},
    {"addMidiEvent", (PyCFunction)MidiNote_addMidiEvent, METH_VARARGS | METH_KEYWORDS, "Add a new midi event in the internal queue."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, properties and arithmetic slots. */
static PyType_Slot MidiNoteType_slots[] = {
    {Py_tp_dealloc, MidiNote_dealloc},
    {Py_tp_doc, "MidiNote objects. Retreive midi note from a midi input."},
    {Py_tp_traverse, MidiNote_traverse},
    {Py_tp_clear, MidiNote_clear},
    {Py_tp_methods, MidiNote_methods},
    {Py_tp_members, MidiNote_members},
    {Py_tp_getset, MidiNote_getset},
    {Py_tp_new, MidiNote_new},
    {0, NULL}
};

/* Public extension type identity. */
static PyType_Spec MidiNoteType_spec =
{
    "_pyo.MidiNote_base",
    sizeof(MidiNote),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MidiNoteType_slots
};

PyTypeObject *PyoCreateMidiNoteType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MidiNoteType_spec, NULL);
}

/* Python ownership and concrete native Notein state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *handler;
    asig_notein dsp;
} Notein;

static void Notein_compute_next_data_frame(Notein *self)
{
    asig_notein_process(&self->dsp);
}

static int Notein_traverse(Notein *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->handler);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Notein_clear(Notein *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_notein_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->handler);
    Py_CLEAR(self->server);

    return 0;
}

static void Notein_dealloc(Notein *self)
{
    pyo_GC_UNTRACK(self);
    Notein_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Notein_getServer(Notein *self)
{
    GET_SERVER
}

static PyObject *Notein_getStream(Notein *self)
{
    GET_STREAM
}

static PyObject *Notein_setMul(Notein *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Notein_setAdd(Notein *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Notein_setDiv(Notein *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Notein_setSub(Notein *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Notein_multiply(Notein *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Notein_add(Notein *self, PyObject *arg)
{
    ADD
}

static PyObject *Notein_sub(Notein *self, PyObject *arg)
{
    SUB
}

static PyObject *Notein_div(Notein *self, PyObject *arg)
{
    DIV
}

static PyObject *Notein_inplace_multiply(Notein *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Notein_inplace_add(Notein *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Notein_inplace_sub(Notein *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Notein_inplace_div(Notein *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Notein_get_mul(Notein *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Notein_set_mul(Notein *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Notein_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Notein_get_add(Notein *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Notein_set_add(Notein *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Notein_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Notein_play(Notein *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Notein_stop(Notein *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Notein_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *handler, *mul = NULL, *add = NULL;
    int voice = 0, mode = 0;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"handler", "voice", "mode", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|iiOO", keywords, &handler, &voice, &mode, &mul, &add))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(handler, PyoType_GetCurrent(PYO_RUNTIME_TYPE_MIDINOTE)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a MidiNote handler.");

        return NULL;
    }

    Notein *self = (Notein *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    MidiNote *owner = (MidiNote *)handler;
    if (owner->server != self->server || owner->dsp.base.sr != asig_server_get_sample_rate(server) || owner->dsp.base.bufsize != asig_server_get_buffer_size(
        server
    ))
    {
        PyErr_SetString(PyExc_ValueError, "Note view and handler configurations must match.");
        Py_DECREF(self);

        return NULL;
    }

    self->handler = Py_NewRef(handler);
    asig_status status = asig_notein_init_from_server(
        &self->dsp,
        server,
        &owner->dsp,
        voice,
        mode,
        NULL
    );
    if (midi_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Notein_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (mul)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMul", mul);
    }

    if (add)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAdd", add);
    }

    asig_object_play(&self->dsp.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Native-backed checked configuration and source properties. */
static PyGetSetDef Notein_getset[] = {
    {"mul", (getter)Notein_get_mul, (setter)Notein_set_mul, NULL, NULL},
    {"add", (getter)Notein_get_add, (setter)Notein_set_add, NULL, NULL},
    {NULL}
};

/* Immutable Python binding identities. */
static PyMemberDef Notein_members[] = {
    {"server", T_OBJECT_EX, offsetof(Notein, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Notein, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling, MIDI and arithmetic methods. */
static PyMethodDef Notein_methods[] =
{
    {"getServer", (PyCFunction)Notein_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Notein_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Notein_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Notein_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)Notein_setMul, METH_O, "Sets Notein mul factor."},
    {"setAdd", (PyCFunction)Notein_setAdd, METH_O, "Sets Notein add factor."},
    {"setSub", (PyCFunction)Notein_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Notein_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, properties and arithmetic slots. */
static PyType_Slot NoteinType_slots[] = {
    {Py_tp_dealloc, Notein_dealloc},
    {Py_tp_doc, "Notein objects. Stream pitch or velocity from a Notein voice."},
    {Py_tp_traverse, Notein_traverse},
    {Py_tp_clear, Notein_clear},
    {Py_tp_methods, Notein_methods},
    {Py_tp_members, Notein_members},
    {Py_tp_getset, Notein_getset},
    {Py_tp_new, Notein_new},
    {Py_nb_add, Notein_add},
    {Py_nb_subtract, Notein_sub},
    {Py_nb_multiply, Notein_multiply},
    {Py_nb_true_divide, Notein_div},
    {Py_nb_inplace_add, Notein_inplace_add},
    {Py_nb_inplace_subtract, Notein_inplace_sub},
    {Py_nb_inplace_multiply, Notein_inplace_multiply},
    {Py_nb_inplace_true_divide, Notein_inplace_div},
    {0, NULL}
};

/* Public extension type identity. */
static PyType_Spec NoteinType_spec =
{
    "_pyo.Notein_base",
    sizeof(Notein),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    NoteinType_slots
};

PyTypeObject *PyoCreateNoteinType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &NoteinType_spec, NULL);
}

/* Python ownership and concrete native NoteinTrig state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *handler;
    asig_notein_trig dsp;
} NoteinTrig;

static void NoteinTrig_compute_next_data_frame(NoteinTrig *self)
{
    asig_notein_trig_process(&self->dsp);
}

static int NoteinTrig_traverse(NoteinTrig *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->handler);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int NoteinTrig_clear(NoteinTrig *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_notein_trig_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->handler);
    Py_CLEAR(self->server);

    return 0;
}

static void NoteinTrig_dealloc(NoteinTrig *self)
{
    pyo_GC_UNTRACK(self);
    NoteinTrig_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *NoteinTrig_getServer(NoteinTrig *self)
{
    GET_SERVER
}

static PyObject *NoteinTrig_getStream(NoteinTrig *self)
{
    GET_STREAM
}

static PyObject *NoteinTrig_setMul(NoteinTrig *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *NoteinTrig_setAdd(NoteinTrig *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *NoteinTrig_setDiv(NoteinTrig *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *NoteinTrig_setSub(NoteinTrig *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *NoteinTrig_multiply(NoteinTrig *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *NoteinTrig_add(NoteinTrig *self, PyObject *arg)
{
    ADD
}

static PyObject *NoteinTrig_sub(NoteinTrig *self, PyObject *arg)
{
    SUB
}

static PyObject *NoteinTrig_div(NoteinTrig *self, PyObject *arg)
{
    DIV
}

static PyObject *NoteinTrig_inplace_multiply(NoteinTrig *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *NoteinTrig_inplace_add(NoteinTrig *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *NoteinTrig_inplace_sub(NoteinTrig *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *NoteinTrig_inplace_div(NoteinTrig *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *NoteinTrig_get_mul(NoteinTrig *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.output.base.mul);
}

static int NoteinTrig_set_mul(NoteinTrig *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = NoteinTrig_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *NoteinTrig_get_add(NoteinTrig *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.output.base.add);
}

static int NoteinTrig_set_add(NoteinTrig *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = NoteinTrig_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *NoteinTrig_play(NoteinTrig *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 0);
}

static PyObject *NoteinTrig_stop(NoteinTrig *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.output.base, args, kwds);
}

static PyObject *NoteinTrig_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *handler, *mul = NULL, *add = NULL;
    int voice = 0, mode = 0;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"handler", "voice", "mode", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|iiOO", keywords, &handler, &voice, &mode, &mul, &add))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(handler, PyoType_GetCurrent(PYO_RUNTIME_TYPE_MIDINOTE)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a MidiNote handler.");

        return NULL;
    }

    NoteinTrig *self = (NoteinTrig *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    MidiNote *owner = (MidiNote *)handler;
    if (owner->server != self->server || owner->dsp.base.sr != asig_server_get_sample_rate(server) || owner->dsp.base.bufsize != asig_server_get_buffer_size(
        server
    ))
    {
        PyErr_SetString(PyExc_ValueError, "Note view and handler configurations must match.");
        Py_DECREF(self);

        return NULL;
    }

    self->handler = Py_NewRef(handler);
    asig_status status = asig_notein_trig_init(
        &self->dsp,
        &owner->dsp,
        voice,
        mode,
        NULL
    );
    if (midi_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(NoteinTrig_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.output.base.stream);
    if (mul)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMul", mul);
    }

    if (add)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAdd", add);
    }

    asig_object_play(&self->dsp.output.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Native-backed checked configuration and source properties. */
static PyGetSetDef NoteinTrig_getset[] = {
    {"mul", (getter)NoteinTrig_get_mul, (setter)NoteinTrig_set_mul, NULL, NULL},
    {"add", (getter)NoteinTrig_get_add, (setter)NoteinTrig_set_add, NULL, NULL},
    {NULL}
};

/* Immutable Python binding identities. */
static PyMemberDef NoteinTrig_members[] = {
    {"server", T_OBJECT_EX, offsetof(NoteinTrig, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(NoteinTrig, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling, MIDI and arithmetic methods. */
static PyMethodDef NoteinTrig_methods[] =
{
    {"getServer", (PyCFunction)NoteinTrig_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)NoteinTrig_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)NoteinTrig_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)NoteinTrig_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)NoteinTrig_setMul, METH_O, "Sets NoteinTrig mul factor."},
    {"setAdd", (PyCFunction)NoteinTrig_setAdd, METH_O, "Sets NoteinTrig add factor."},
    {"setSub", (PyCFunction)NoteinTrig_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)NoteinTrig_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, properties and arithmetic slots. */
static PyType_Slot NoteinTrigType_slots[] = {
    {Py_tp_dealloc, NoteinTrig_dealloc},
    {Py_tp_doc, "NoteinTrig objects. Stream noteon or noteoff trigger from a Notein voice."},
    {Py_tp_traverse, NoteinTrig_traverse},
    {Py_tp_clear, NoteinTrig_clear},
    {Py_tp_methods, NoteinTrig_methods},
    {Py_tp_members, NoteinTrig_members},
    {Py_tp_getset, NoteinTrig_getset},
    {Py_tp_new, NoteinTrig_new},
    {Py_nb_add, NoteinTrig_add},
    {Py_nb_subtract, NoteinTrig_sub},
    {Py_nb_multiply, NoteinTrig_multiply},
    {Py_nb_true_divide, NoteinTrig_div},
    {Py_nb_inplace_add, NoteinTrig_inplace_add},
    {Py_nb_inplace_subtract, NoteinTrig_inplace_sub},
    {Py_nb_inplace_multiply, NoteinTrig_inplace_multiply},
    {Py_nb_inplace_true_divide, NoteinTrig_inplace_div},
    {0, NULL}
};

/* Public extension type identity. */
static PyType_Spec NoteinTrigType_spec =
{
    "_pyo.NoteinTrig_base",
    sizeof(NoteinTrig),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    NoteinTrigType_slots
};

PyTypeObject *PyoCreateNoteinTrigType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &NoteinTrigType_spec, NULL);
}

/* Python ownership and concrete native MidiAdsr state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_midi_adsr dsp;
} MidiAdsr;

static void MidiAdsr_compute_next_data_frame(MidiAdsr *self)
{
    asig_midi_adsr_process(&self->dsp);
}

static int MidiAdsr_traverse(MidiAdsr *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int MidiAdsr_clear(MidiAdsr *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_midi_adsr_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Py_CLEAR(self->server);

    return 0;
}

static void MidiAdsr_dealloc(MidiAdsr *self)
{
    pyo_GC_UNTRACK(self);
    MidiAdsr_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *MidiAdsr_getServer(MidiAdsr *self)
{
    GET_SERVER
}

static PyObject *MidiAdsr_getStream(MidiAdsr *self)
{
    GET_STREAM
}

static PyObject *MidiAdsr_setMul(MidiAdsr *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *MidiAdsr_setAdd(MidiAdsr *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *MidiAdsr_setDiv(MidiAdsr *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *MidiAdsr_setSub(MidiAdsr *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *MidiAdsr_multiply(MidiAdsr *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *MidiAdsr_add(MidiAdsr *self, PyObject *arg)
{
    ADD
}

static PyObject *MidiAdsr_sub(MidiAdsr *self, PyObject *arg)
{
    SUB
}

static PyObject *MidiAdsr_div(MidiAdsr *self, PyObject *arg)
{
    DIV
}

static PyObject *MidiAdsr_inplace_multiply(MidiAdsr *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *MidiAdsr_inplace_add(MidiAdsr *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *MidiAdsr_inplace_sub(MidiAdsr *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *MidiAdsr_inplace_div(MidiAdsr *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *MidiAdsr_get_mul(MidiAdsr *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int MidiAdsr_set_mul(MidiAdsr *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MidiAdsr_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiAdsr_get_add(MidiAdsr *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int MidiAdsr_set_add(MidiAdsr *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MidiAdsr_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiAdsr_play(MidiAdsr *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *MidiAdsr_stop(MidiAdsr *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *MidiAdsr_setAttack(MidiAdsr *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (midi_error(asig_midi_adsr_set_attack(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiAdsr_get_attack(MidiAdsr *self, void *closure)
{
    (void)closure;

    return PyFloat_FromDouble(self->dsp.attack);
}

static int MidiAdsr_set_attack(MidiAdsr *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = MidiAdsr_setAttack(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiAdsr_setDecay(MidiAdsr *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (midi_error(asig_midi_adsr_set_decay(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiAdsr_get_decay(MidiAdsr *self, void *closure)
{
    (void)closure;

    return PyFloat_FromDouble(self->dsp.decay);
}

static int MidiAdsr_set_decay(MidiAdsr *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = MidiAdsr_setDecay(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiAdsr_setSustain(MidiAdsr *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (midi_error(asig_midi_adsr_set_sustain(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiAdsr_get_sustain(MidiAdsr *self, void *closure)
{
    (void)closure;

    return PyFloat_FromDouble(self->dsp.sustain);
}

static int MidiAdsr_set_sustain(MidiAdsr *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = MidiAdsr_setSustain(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiAdsr_setRelease(MidiAdsr *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (midi_error(asig_midi_adsr_set_release(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiAdsr_get_release(MidiAdsr *self, void *closure)
{
    (void)closure;

    return PyFloat_FromDouble(self->dsp.release);
}

static int MidiAdsr_set_release(MidiAdsr *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = MidiAdsr_setRelease(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiAdsr_setExp(MidiAdsr *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (midi_error(asig_midi_adsr_set_exp(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiAdsr_get_exp(MidiAdsr *self, void *closure)
{
    (void)closure;

    return PyFloat_FromDouble(self->dsp.exp);
}

static int MidiAdsr_set_exp(MidiAdsr *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = MidiAdsr_setExp(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiAdsr_setInput(MidiAdsr *self, PyObject *arg)
{
    Stream *source = Asig_GetStream(arg, self->dsp.base.bufsize);
    if (!source)
    {
        return NULL;
    }

    if (midi_error(asig_midi_adsr_set_input(&self->dsp, source->core)) < 0)
    {
        Py_DECREF(source);

        return NULL;
    }

    PyObject *previous = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(arg);
    self->input_stream = source;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *MidiAdsr_get_input(MidiAdsr *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input);
}

static int MidiAdsr_set_input(MidiAdsr *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete the MIDI gate connection.");

        return -1;
    }

    PyObject *result = MidiAdsr_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiAdsr_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    MYFLT attack = .01, decay = .05, sustain = .707, release = .1;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"input", "attack", "decay", "sustain", "release", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        TYPE_O_FFFFOO,
        keywords,
        &input,
        &attack,
        &decay,
        &sustain,
        &release,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    MidiAdsr *self = (MidiAdsr *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_stream = Asig_GetStream(input, asig_server_get_buffer_size(server));
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_midi_adsr_init_from_server(
        &self->dsp,
        server,
        self->input_stream->core,
        attack,
        decay,
        sustain,
        release,
        NULL
    );
    if (midi_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MidiAdsr_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (mul)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMul", mul);
    }

    if (add)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAdd", add);
    }

    asig_object_play(&self->dsp.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Native-backed checked configuration and source properties. */
static PyGetSetDef MidiAdsr_getset[] = {
    {"attack", (getter)MidiAdsr_get_attack, (setter)MidiAdsr_set_attack, NULL, NULL},
    {"decay", (getter)MidiAdsr_get_decay, (setter)MidiAdsr_set_decay, NULL, NULL},
    {"sustain", (getter)MidiAdsr_get_sustain, (setter)MidiAdsr_set_sustain, NULL, NULL},
    {"release", (getter)MidiAdsr_get_release, (setter)MidiAdsr_set_release, NULL, NULL},
    {"exp", (getter)MidiAdsr_get_exp, (setter)MidiAdsr_set_exp, NULL, NULL},
    {"input", (getter)MidiAdsr_get_input, (setter)MidiAdsr_set_input, NULL, NULL},
    {"mul", (getter)MidiAdsr_get_mul, (setter)MidiAdsr_set_mul, NULL, NULL},
    {"add", (getter)MidiAdsr_get_add, (setter)MidiAdsr_set_add, NULL, NULL},
    {NULL}
};

/* Immutable Python binding identities. */
static PyMemberDef MidiAdsr_members[] = {
    {"server", T_OBJECT_EX, offsetof(MidiAdsr, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(MidiAdsr, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling, MIDI and arithmetic methods. */
static PyMethodDef MidiAdsr_methods[] =
{
    {"getServer", (PyCFunction)MidiAdsr_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)MidiAdsr_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)MidiAdsr_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)MidiAdsr_stop, METH_VARARGS | METH_KEYWORDS, "Starts fadeout and stops computing."},
    {"setInput", (PyCFunction)MidiAdsr_setInput, METH_O, "Replace the gate stream."},
    {"setMul", (PyCFunction)MidiAdsr_setMul, METH_O, "Sets MidiAdsr mul factor."},
    {"setAdd", (PyCFunction)MidiAdsr_setAdd, METH_O, "Sets MidiAdsr add factor."},
    {"setSub", (PyCFunction)MidiAdsr_setSub, METH_O, "Sets inverse add factor."},
    {"setAttack", (PyCFunction)MidiAdsr_setAttack, METH_O, "Sets attack time in seconds."},
    {"setDecay", (PyCFunction)MidiAdsr_setDecay, METH_O, "Sets decay time in seconds."},
    {"setSustain", (PyCFunction)MidiAdsr_setSustain, METH_O, "Sets sustain level in percent of note amplitude."},
    {"setRelease", (PyCFunction)MidiAdsr_setRelease, METH_O, "Sets release time in seconds."},
    {"setExp", (PyCFunction)MidiAdsr_setExp, METH_O, "Sets the exponent factor for exponential envelope."},
    {"setDiv", (PyCFunction)MidiAdsr_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, properties and arithmetic slots. */
static PyType_Slot MidiAdsrType_slots[] = {
    {Py_tp_dealloc, MidiAdsr_dealloc},
    {Py_tp_doc, "MidiAdsr objects. Generates MidiAdsr envelope signal."},
    {Py_tp_traverse, MidiAdsr_traverse},
    {Py_tp_clear, MidiAdsr_clear},
    {Py_tp_methods, MidiAdsr_methods},
    {Py_tp_members, MidiAdsr_members},
    {Py_tp_getset, MidiAdsr_getset},
    {Py_tp_new, MidiAdsr_new},
    {Py_nb_add, MidiAdsr_add},
    {Py_nb_subtract, MidiAdsr_sub},
    {Py_nb_multiply, MidiAdsr_multiply},
    {Py_nb_true_divide, MidiAdsr_div},
    {Py_nb_inplace_add, MidiAdsr_inplace_add},
    {Py_nb_inplace_subtract, MidiAdsr_inplace_sub},
    {Py_nb_inplace_multiply, MidiAdsr_inplace_multiply},
    {Py_nb_inplace_true_divide, MidiAdsr_inplace_div},
    {0, NULL}
};

/* Public extension type identity. */
static PyType_Spec MidiAdsrType_spec =
{
    "_pyo.MidiAdsr_base",
    sizeof(MidiAdsr),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MidiAdsrType_slots
};

PyTypeObject *PyoCreateMidiAdsrType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MidiAdsrType_spec, NULL);
}

/* Python ownership and concrete native MidiDelAdsr state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_midi_del_adsr dsp;
} MidiDelAdsr;

static void MidiDelAdsr_compute_next_data_frame(MidiDelAdsr *self)
{
    asig_midi_del_adsr_process(&self->dsp);
}

static int MidiDelAdsr_traverse(MidiDelAdsr *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int MidiDelAdsr_clear(MidiDelAdsr *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_midi_del_adsr_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Py_CLEAR(self->server);

    return 0;
}

static void MidiDelAdsr_dealloc(MidiDelAdsr *self)
{
    pyo_GC_UNTRACK(self);
    MidiDelAdsr_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *MidiDelAdsr_getServer(MidiDelAdsr *self)
{
    GET_SERVER
}

static PyObject *MidiDelAdsr_getStream(MidiDelAdsr *self)
{
    GET_STREAM
}

static PyObject *MidiDelAdsr_setMul(MidiDelAdsr *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *MidiDelAdsr_setAdd(MidiDelAdsr *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *MidiDelAdsr_setDiv(MidiDelAdsr *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *MidiDelAdsr_setSub(MidiDelAdsr *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *MidiDelAdsr_multiply(MidiDelAdsr *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *MidiDelAdsr_add(MidiDelAdsr *self, PyObject *arg)
{
    ADD
}

static PyObject *MidiDelAdsr_sub(MidiDelAdsr *self, PyObject *arg)
{
    SUB
}

static PyObject *MidiDelAdsr_div(MidiDelAdsr *self, PyObject *arg)
{
    DIV
}

static PyObject *MidiDelAdsr_inplace_multiply(MidiDelAdsr *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *MidiDelAdsr_inplace_add(MidiDelAdsr *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *MidiDelAdsr_inplace_sub(MidiDelAdsr *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *MidiDelAdsr_inplace_div(MidiDelAdsr *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *MidiDelAdsr_get_mul(MidiDelAdsr *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int MidiDelAdsr_set_mul(MidiDelAdsr *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MidiDelAdsr_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiDelAdsr_get_add(MidiDelAdsr *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int MidiDelAdsr_set_add(MidiDelAdsr *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MidiDelAdsr_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiDelAdsr_play(MidiDelAdsr *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *MidiDelAdsr_stop(MidiDelAdsr *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *MidiDelAdsr_setDelay(MidiDelAdsr *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (midi_error(asig_midi_del_adsr_set_delay(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiDelAdsr_get_delay(MidiDelAdsr *self, void *closure)
{
    (void)closure;

    return PyFloat_FromDouble(self->dsp.delay);
}

static int MidiDelAdsr_set_delay(MidiDelAdsr *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = MidiDelAdsr_setDelay(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiDelAdsr_setAttack(MidiDelAdsr *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (midi_error(asig_midi_del_adsr_set_attack(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiDelAdsr_get_attack(MidiDelAdsr *self, void *closure)
{
    (void)closure;

    return PyFloat_FromDouble(self->dsp.attack);
}

static int MidiDelAdsr_set_attack(MidiDelAdsr *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = MidiDelAdsr_setAttack(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiDelAdsr_setDecay(MidiDelAdsr *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (midi_error(asig_midi_del_adsr_set_decay(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiDelAdsr_get_decay(MidiDelAdsr *self, void *closure)
{
    (void)closure;

    return PyFloat_FromDouble(self->dsp.decay);
}

static int MidiDelAdsr_set_decay(MidiDelAdsr *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = MidiDelAdsr_setDecay(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiDelAdsr_setSustain(MidiDelAdsr *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (midi_error(asig_midi_del_adsr_set_sustain(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiDelAdsr_get_sustain(MidiDelAdsr *self, void *closure)
{
    (void)closure;

    return PyFloat_FromDouble(self->dsp.sustain);
}

static int MidiDelAdsr_set_sustain(MidiDelAdsr *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = MidiDelAdsr_setSustain(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiDelAdsr_setRelease(MidiDelAdsr *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (midi_error(asig_midi_del_adsr_set_release(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiDelAdsr_get_release(MidiDelAdsr *self, void *closure)
{
    (void)closure;

    return PyFloat_FromDouble(self->dsp.release);
}

static int MidiDelAdsr_set_release(MidiDelAdsr *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = MidiDelAdsr_setRelease(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiDelAdsr_setExp(MidiDelAdsr *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (midi_error(asig_midi_del_adsr_set_exp(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiDelAdsr_get_exp(MidiDelAdsr *self, void *closure)
{
    (void)closure;

    return PyFloat_FromDouble(self->dsp.exp);
}

static int MidiDelAdsr_set_exp(MidiDelAdsr *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = MidiDelAdsr_setExp(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiDelAdsr_setInput(MidiDelAdsr *self, PyObject *arg)
{
    Stream *source = Asig_GetStream(arg, self->dsp.base.bufsize);
    if (!source)
    {
        return NULL;
    }

    if (midi_error(asig_midi_del_adsr_set_input(&self->dsp, source->core)) < 0)
    {
        Py_DECREF(source);

        return NULL;
    }

    PyObject *previous = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(arg);
    self->input_stream = source;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *MidiDelAdsr_get_input(MidiDelAdsr *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input);
}

static int MidiDelAdsr_set_input(MidiDelAdsr *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete the MIDI gate connection.");

        return -1;
    }

    PyObject *result = MidiDelAdsr_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiDelAdsr_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    MYFLT delay = 0, attack = .01, decay = .05, sustain = .707, release = .1;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"input", "delay", "attack", "decay", "sustain", "release", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        TYPE_O_FFFFFOO,
        keywords,
        &input,
        &delay,
        &attack,
        &decay,
        &sustain,
        &release,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    MidiDelAdsr *self = (MidiDelAdsr *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_stream = Asig_GetStream(input, asig_server_get_buffer_size(server));
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_midi_del_adsr_init_from_server(
        &self->dsp,
        server,
        self->input_stream->core,
        delay,
        attack,
        decay,
        sustain,
        release,
        NULL
    );
    if (midi_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MidiDelAdsr_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (mul)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMul", mul);
    }

    if (add)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAdd", add);
    }

    asig_object_play(&self->dsp.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Native-backed checked configuration and source properties. */
static PyGetSetDef MidiDelAdsr_getset[] = {
    {"delay", (getter)MidiDelAdsr_get_delay, (setter)MidiDelAdsr_set_delay, NULL, NULL},
    {"attack", (getter)MidiDelAdsr_get_attack, (setter)MidiDelAdsr_set_attack, NULL, NULL},
    {"decay", (getter)MidiDelAdsr_get_decay, (setter)MidiDelAdsr_set_decay, NULL, NULL},
    {"sustain", (getter)MidiDelAdsr_get_sustain, (setter)MidiDelAdsr_set_sustain, NULL, NULL},
    {"release", (getter)MidiDelAdsr_get_release, (setter)MidiDelAdsr_set_release, NULL, NULL},
    {"exp", (getter)MidiDelAdsr_get_exp, (setter)MidiDelAdsr_set_exp, NULL, NULL},
    {"input", (getter)MidiDelAdsr_get_input, (setter)MidiDelAdsr_set_input, NULL, NULL},
    {"mul", (getter)MidiDelAdsr_get_mul, (setter)MidiDelAdsr_set_mul, NULL, NULL},
    {"add", (getter)MidiDelAdsr_get_add, (setter)MidiDelAdsr_set_add, NULL, NULL},
    {NULL}
};

/* Immutable Python binding identities. */
static PyMemberDef MidiDelAdsr_members[] = {
    {"server", T_OBJECT_EX, offsetof(MidiDelAdsr, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(MidiDelAdsr, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling, MIDI and arithmetic methods. */
static PyMethodDef MidiDelAdsr_methods[] =
{
    {"getServer", (PyCFunction)MidiDelAdsr_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)MidiDelAdsr_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)MidiDelAdsr_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)MidiDelAdsr_stop, METH_VARARGS | METH_KEYWORDS, "Starts fadeout and stops computing."},
    {"setInput", (PyCFunction)MidiDelAdsr_setInput, METH_O, "Replace the gate stream."},
    {"setMul", (PyCFunction)MidiDelAdsr_setMul, METH_O, "Sets MidiDelAdsr mul factor."},
    {"setAdd", (PyCFunction)MidiDelAdsr_setAdd, METH_O, "Sets MidiDelAdsr add factor."},
    {"setSub", (PyCFunction)MidiDelAdsr_setSub, METH_O, "Sets inverse add factor."},
    {"setDelay", (PyCFunction)MidiDelAdsr_setDelay, METH_O, "Sets delay time in seconds."},
    {"setAttack", (PyCFunction)MidiDelAdsr_setAttack, METH_O, "Sets attack time in seconds."},
    {"setDecay", (PyCFunction)MidiDelAdsr_setDecay, METH_O, "Sets decay time in seconds."},
    {"setSustain", (PyCFunction)MidiDelAdsr_setSustain, METH_O, "Sets sustain level in percent of note amplitude."},
    {"setRelease", (PyCFunction)MidiDelAdsr_setRelease, METH_O, "Sets release time in seconds."},
    {"setExp", (PyCFunction)MidiDelAdsr_setExp, METH_O, "Sets the exponent factor for exponential envelope."},
    {"setDiv", (PyCFunction)MidiDelAdsr_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, properties and arithmetic slots. */
static PyType_Slot MidiDelAdsrType_slots[] = {
    {Py_tp_dealloc, MidiDelAdsr_dealloc},
    {Py_tp_doc, "MidiDelAdsr objects. Generates MidiDelAdsr envelope signal."},
    {Py_tp_traverse, MidiDelAdsr_traverse},
    {Py_tp_clear, MidiDelAdsr_clear},
    {Py_tp_methods, MidiDelAdsr_methods},
    {Py_tp_members, MidiDelAdsr_members},
    {Py_tp_getset, MidiDelAdsr_getset},
    {Py_tp_new, MidiDelAdsr_new},
    {Py_nb_add, MidiDelAdsr_add},
    {Py_nb_subtract, MidiDelAdsr_sub},
    {Py_nb_multiply, MidiDelAdsr_multiply},
    {Py_nb_true_divide, MidiDelAdsr_div},
    {Py_nb_inplace_add, MidiDelAdsr_inplace_add},
    {Py_nb_inplace_subtract, MidiDelAdsr_inplace_sub},
    {Py_nb_inplace_multiply, MidiDelAdsr_inplace_multiply},
    {Py_nb_inplace_true_divide, MidiDelAdsr_inplace_div},
    {0, NULL}
};

/* Public extension type identity. */
static PyType_Spec MidiDelAdsrType_spec =
{
    "_pyo.MidiDelAdsr_base",
    sizeof(MidiDelAdsr),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MidiDelAdsrType_slots
};

PyTypeObject *PyoCreateMidiDelAdsrType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MidiDelAdsrType_spec, NULL);
}

/* Python ownership and concrete native RawMidi state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PyObject *callable;
    asig_raw_midi dsp;
} RawMidi;

static void RawMidi_on_event(void *object, int status, int first, int second)
{
    RawMidi *self = object;
    PyObject *callable = Py_NewRef(self->callable);
    PyObject *result = PyObject_CallFunction(callable, "iii", status, first, second);
    Py_DECREF(callable);
    if (!result)
    {
        PyErr_Print();
    }
    else
    {
        Py_DECREF(result);
    }
}

static void RawMidi_compute_next_data_frame(RawMidi *self)
{
    Server_getMidiInput((Server *)self->server);
    asig_raw_midi_process(&self->dsp);
}

static int RawMidi_traverse(RawMidi *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->callable);

    return 0;
}

static int RawMidi_clear(RawMidi *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_raw_midi_destroy(&self->dsp);
    Py_CLEAR(self->callable);
    Py_CLEAR(self->server);

    return 0;
}

static void RawMidi_dealloc(RawMidi *self)
{
    pyo_GC_UNTRACK(self);
    RawMidi_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *RawMidi_getServer(RawMidi *self)
{
    GET_SERVER
}

static PyObject *RawMidi_getStream(RawMidi *self)
{
    GET_STREAM
}

static PyObject *RawMidi_play(RawMidi *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *RawMidi_stop(RawMidi *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *RawMidi_setFunction(RawMidi *self, PyObject *arg)
{
    if (!PyCallable_Check(arg))
    {
        PyErr_SetString(PyExc_TypeError, "The callable attribute must be a valid Python function.");

        return NULL;
    }

    Py_XSETREF(self->callable, Py_NewRef(arg));
    Py_RETURN_NONE;
}

static PyObject *RawMidi_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *callable;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"callable", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O", keywords, &callable))
    {
        return NULL;
    }

    if (!PyCallable_Check(callable))
    {
        PyErr_SetString(PyExc_TypeError, "A valid MIDI callback is required.");

        return NULL;
    }

    RawMidi *self = (RawMidi *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->callable = Py_NewRef(callable);
    asig_status status = asig_raw_midi_init_from_server(
        &self->dsp,
        server,
        Server_getMidiInput((Server *)self->server),
        RawMidi_on_event,
        self,
        NULL
    );
    if (midi_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(RawMidi_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    asig_object_play(&self->dsp.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Immutable Python binding identities. */
static PyMemberDef RawMidi_members[] = {
    {"server", T_OBJECT_EX, offsetof(RawMidi, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(RawMidi, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling, MIDI and arithmetic methods. */
static PyMethodDef RawMidi_methods[] =
{
    {"getServer", (PyCFunction)RawMidi_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)RawMidi_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)RawMidi_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)RawMidi_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setFunction", (PyCFunction)RawMidi_setFunction, METH_O, "Sets the function to be called."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, properties and arithmetic slots. */
static PyType_Slot RawMidiType_slots[] = {
    {Py_tp_dealloc, RawMidi_dealloc},
    {Py_tp_doc, "RawMidi objects. Calls a function with midi data as arguments."},
    {Py_tp_traverse, RawMidi_traverse},
    {Py_tp_clear, RawMidi_clear},
    {Py_tp_methods, RawMidi_methods},
    {Py_tp_members, RawMidi_members},
    {Py_tp_new, RawMidi_new},
    {0, NULL}
};

/* Public extension type identity. */
static PyType_Spec RawMidiType_spec =
{
    "_pyo.RawMidi_base",
    sizeof(RawMidi),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    RawMidiType_slots
};

PyTypeObject *PyoCreateRawMidiType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &RawMidiType_spec, NULL);
}

/* Python ownership and concrete native MidiLinseg state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    PyObject *pointslist;
    TriggerStream *trig_stream;
    asig_midi_linseg dsp;
} MidiLinseg;

static void MidiLinseg_compute_next_data_frame(MidiLinseg *self)
{
    asig_midi_linseg_process(&self->dsp);
}

static int MidiLinseg_traverse(MidiLinseg *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->pointslist);
    Py_VISIT(self->trig_stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int MidiLinseg_clear(MidiLinseg *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    if (self->trig_stream)
    {
        self->trig_stream->data = NULL;
        Py_CLEAR(self->trig_stream->owner);
    }

    asig_midi_linseg_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->trig_stream);
    Py_CLEAR(self->pointslist);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Py_CLEAR(self->server);

    return 0;
}

static void MidiLinseg_dealloc(MidiLinseg *self)
{
    pyo_GC_UNTRACK(self);
    MidiLinseg_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *MidiLinseg_getServer(MidiLinseg *self)
{
    GET_SERVER
}

static PyObject *MidiLinseg_getStream(MidiLinseg *self)
{
    GET_STREAM
}

static PyObject *MidiLinseg_setMul(MidiLinseg *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *MidiLinseg_setAdd(MidiLinseg *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *MidiLinseg_setDiv(MidiLinseg *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *MidiLinseg_setSub(MidiLinseg *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *MidiLinseg_multiply(MidiLinseg *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *MidiLinseg_add(MidiLinseg *self, PyObject *arg)
{
    ADD
}

static PyObject *MidiLinseg_sub(MidiLinseg *self, PyObject *arg)
{
    SUB
}

static PyObject *MidiLinseg_div(MidiLinseg *self, PyObject *arg)
{
    DIV
}

static PyObject *MidiLinseg_inplace_multiply(MidiLinseg *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *MidiLinseg_inplace_add(MidiLinseg *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *MidiLinseg_inplace_sub(MidiLinseg *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *MidiLinseg_inplace_div(MidiLinseg *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *MidiLinseg_get_mul(MidiLinseg *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int MidiLinseg_set_mul(MidiLinseg *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MidiLinseg_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiLinseg_get_add(MidiLinseg *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int MidiLinseg_set_add(MidiLinseg *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MidiLinseg_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiLinseg_play(MidiLinseg *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *MidiLinseg_stop(MidiLinseg *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *MidiLinseg_setHold(MidiLinseg *self, PyObject *arg)
{
    int value;
    if (midi_integer(arg, &value) < 0)
    {
        return NULL;
    }

    if (midi_error(asig_midi_linseg_set_hold(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MidiLinseg_get_hold(MidiLinseg *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.pending_hold);
}

static int MidiLinseg_set_hold(MidiLinseg *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MIDI settings.");

        return -1;
    }

    PyObject *result = MidiLinseg_setHold(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiLinseg_setInput(MidiLinseg *self, PyObject *arg)
{
    Stream *source = Asig_GetStream(arg, self->dsp.base.bufsize);
    if (!source)
    {
        return NULL;
    }

    if (midi_error(asig_midi_linseg_set_input(&self->dsp, source->core)) < 0)
    {
        Py_DECREF(source);

        return NULL;
    }

    PyObject *previous = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(arg);
    self->input_stream = source;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *MidiLinseg_get_input(MidiLinseg *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input);
}

static int MidiLinseg_set_input(MidiLinseg *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete the MIDI gate connection.");

        return -1;
    }

    PyObject *result = MidiLinseg_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiLinseg_setList(MidiLinseg *self, PyObject *arg)
{
    int count;
    asig_sample *points = midi_points(arg, &count);
    if (!points)
    {
        return NULL;
    }

    asig_status status = asig_midi_linseg_set_points(&self->dsp, points, points + count, count);
    PyMem_Free(points);
    if (midi_error(status) < 0)
    {
        return NULL;
    }

    Py_XSETREF(self->pointslist, Py_NewRef(arg));
    Py_RETURN_NONE;
}

static PyObject *MidiLinseg_get_pointslist(MidiLinseg *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->pointslist);
}

static int MidiLinseg_set_pointslist(MidiLinseg *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete envelope points.");

        return -1;
    }

    PyObject *result = MidiLinseg_setList(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MidiLinseg_getTriggerStream(MidiLinseg *self)
{
    if (!self->trig_stream)
    {
        PyErr_SetString(PyExc_RuntimeError, "MIDI completion stream is unavailable.");

        return NULL;
    }

    if (!self->trig_stream->owner)
    {
        self->trig_stream->owner = Py_NewRef(self);
    }

    return Py_NewRef(self->trig_stream);
}

static PyObject *MidiLinseg_get_trig_stream(MidiLinseg *self, void *closure)
{
    (void)closure;

    return MidiLinseg_getTriggerStream(self);
}

static PyObject *MidiLinseg_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *points, *mul = NULL, *add = NULL;
    int hold = 0;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"input", "list", "hold", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OO|iOO", keywords, &input, &points, &hold, &mul, &add))
    {
        return NULL;
    }

    MidiLinseg *self = (MidiLinseg *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_stream = Asig_GetStream(input, asig_server_get_buffer_size(server));
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    int count;
    asig_sample *storage = midi_points(points, &count);
    if (!storage)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->pointslist = Py_NewRef(points);
    asig_status status = asig_midi_linseg_init_from_server(
        &self->dsp,
        server,
        self->input_stream->core,
        storage,
        storage + count,
        count,
        hold,
        NULL
    );
    PyMem_Free(storage);
    if (midi_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    PyTypeObject *trigger_type = PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM);
    self->trig_stream = (TriggerStream *)trigger_type->tp_alloc(trigger_type, 0);
    if (!self->trig_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->trig_stream->data = self->dsp.trigs_buffer;
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MidiLinseg_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (mul)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMul", mul);
    }

    if (add)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAdd", add);
    }

    asig_object_play(&self->dsp.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Native-backed checked configuration and source properties. */
static PyGetSetDef MidiLinseg_getset[] = {
    {"hold", (getter)MidiLinseg_get_hold, (setter)MidiLinseg_set_hold, NULL, NULL},
    {"input", (getter)MidiLinseg_get_input, (setter)MidiLinseg_set_input, NULL, NULL},
    {"pointslist", (getter)MidiLinseg_get_pointslist, (setter)MidiLinseg_set_pointslist, NULL, NULL},
    {"mul", (getter)MidiLinseg_get_mul, (setter)MidiLinseg_set_mul, NULL, NULL},
    {"add", (getter)MidiLinseg_get_add, (setter)MidiLinseg_set_add, NULL, NULL},
    {"trig_stream", (getter)MidiLinseg_get_trig_stream, NULL, NULL, NULL},
    {NULL}
};

/* Immutable Python binding identities. */
static PyMemberDef MidiLinseg_members[] = {
    {"server", T_OBJECT_EX, offsetof(MidiLinseg, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(MidiLinseg, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling, MIDI and arithmetic methods. */
static PyMethodDef MidiLinseg_methods[] =
{
    {"getServer", (PyCFunction)MidiLinseg_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)MidiLinseg_getStream, METH_NOARGS, "Returns stream object."},
    {"_getTriggerStream", (PyCFunction)MidiLinseg_getTriggerStream, METH_NOARGS, "Returns trigger stream object."},
    {"play", (PyCFunction)MidiLinseg_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)MidiLinseg_stop, METH_VARARGS | METH_KEYWORDS, "Starts fadeout and stops computing."},
    {"setList", (PyCFunction)MidiLinseg_setList, METH_O, "Sets target points list."},
    {"setHold", (PyCFunction)MidiLinseg_setHold, METH_O, "Sets hold point."},
    {"setInput", (PyCFunction)MidiLinseg_setInput, METH_O, "Replace the gate stream."},
    {"setMul", (PyCFunction)MidiLinseg_setMul, METH_O, "Sets MidiLinseg mul factor."},
    {"setAdd", (PyCFunction)MidiLinseg_setAdd, METH_O, "Sets MidiLinseg add factor."},
    {"setSub", (PyCFunction)MidiLinseg_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)MidiLinseg_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, properties and arithmetic slots. */
static PyType_Slot MidiLinsegType_slots[] = {
    {Py_tp_dealloc, MidiLinseg_dealloc},
    {Py_tp_doc, "MidiLinseg objects. Generates a linear segments break-points line."},
    {Py_tp_traverse, MidiLinseg_traverse},
    {Py_tp_clear, MidiLinseg_clear},
    {Py_tp_methods, MidiLinseg_methods},
    {Py_tp_members, MidiLinseg_members},
    {Py_tp_getset, MidiLinseg_getset},
    {Py_tp_new, MidiLinseg_new},
    {Py_nb_add, MidiLinseg_add},
    {Py_nb_subtract, MidiLinseg_sub},
    {Py_nb_multiply, MidiLinseg_multiply},
    {Py_nb_true_divide, MidiLinseg_div},
    {Py_nb_inplace_add, MidiLinseg_inplace_add},
    {Py_nb_inplace_subtract, MidiLinseg_inplace_sub},
    {Py_nb_inplace_multiply, MidiLinseg_inplace_multiply},
    {Py_nb_inplace_true_divide, MidiLinseg_inplace_div},
    {0, NULL}
};

/* Public extension type identity. */
static PyType_Spec MidiLinsegType_spec =
{
    "_pyo.MidiLinseg_base",
    sizeof(MidiLinseg),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MidiLinsegType_slots
};

PyTypeObject *PyoCreateMidiLinsegType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MidiLinsegType_spec, NULL);
}
