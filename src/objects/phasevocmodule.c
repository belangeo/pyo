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

#include <Python.h>
#include "structmember.h"
#include <math.h>
#include "pyomodule.h"
#include "streammodule.h"
#include "pvstreammodule.h"
#include "servermodule.h"
#include "dummymodule.h"
#include "tablemodule.h"
#include "fft.h"
#include "wind.h"
#include "asigmodule.h"

#include <limits.h>
#include <string.h>

static int pv_error(asig_status status)
{
    if (status == ASIG_OK)
    {
        return 0;
    }

    if (status == ASIG_OUT_OF_MEMORY)
    {
        PyErr_NoMemory();
    }
    else { PyErr_SetString(PyExc_ValueError, "Invalid phase-vocoder configuration or connection."); }
    return -1;
}

/* Normalize documented positive power-of-two requests without overflowing signed integers. */
static int pv_power_of_two(int value)
{
    if (value <= 0 || value > INT_MAX / 8)
    {
        PyErr_SetString(PyExc_ValueError, "Unsupported phase-vocoder dimension.");
        return 0;
    }

    int result = 1;
    while (result < value)
    {
        result *= 2;
    }

    return result;
}

static int pv_audio_input(AsigParameter *reference, PyObject *object, int frames)
{
    Stream *stream = Asig_GetStream(object, frames);
    if (!stream)
    {
        return -1;
    }

    Py_INCREF(object);
    reference->object = object;
    reference->stream = stream;
    return 0;
}

static PVStream *pv_output(asig_pv_stream *core, PyObject *owner)
{
    PyTypeObject *type = PyoType_GetCurrent(PYO_RUNTIME_TYPE_PV_STREAM);
    PVStream *stream = (PVStream *)type->tp_alloc(type, 0);
    if (stream)
    {
        PVStream_bindCore(stream, core, owner);
    }

    return stream;
}

/* Report a control-preparation failure once, without leaving errors pending in void audio callbacks. */
static void pv_report(asig_status *previous, asig_status status)
{
    if (status != ASIG_OK && *previous != status)
    {
        pv_error(status);
        PyErr_Print();
    }

    *previous = status;
}

/* Python-owned analysis connections, callbacks and deferred structural edits. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter input;
    AsigParameter pending_input;
    PVStream *pv_stream;
    PyObject *callback;
    asig_pv_anal dsp;
    int processing;
    int pending_size, pending_overlaps;
    asig_status last_status;
} PVAnal;

static void PVAnal_frame(
    void *object,
    const asig_sample *magnitudes,
    const asig_sample *frequencies,
    int bins,
    int offset
)
{
    PVAnal *self = object;
    (void)offset;
    PyObject *callback = self->callback;
    if (!callback || callback == Py_None)
    {
        return;
    }

    Py_INCREF(callback);
    PyObject *mag = PyList_New(bins), *freq = PyList_New(bins);
    if (mag && freq)
    {
        for (int i = 0; i < bins; i++)
        {
            PyObject *m = PyFloat_FromDouble(magnitudes[i]);
            PyObject *f = PyFloat_FromDouble(frequencies[i]);
            if (!m || !f)
            {
                Py_XDECREF(m);
                Py_XDECREF(f);
                break;
            }

            PyList_SET_ITEM(mag, i, m);
            PyList_SET_ITEM(freq, i, f);
        }

        if (!PyErr_Occurred())
        {
            PyObject *result = PyObject_CallFunctionObjArgs(callback, mag, freq, NULL);
            Py_XDECREF(result);
        }
    }

    Py_XDECREF(mag);
    Py_XDECREF(freq);
    Py_DECREF(callback);
    if (PyErr_Occurred())
    {
        PyErr_Print();
    }
}

static void PVAnal_compute(PVAnal *self)
{
    if (self->processing)
    {
        PyErr_SetString(PyExc_RuntimeError, "Recursive PV analysis is not supported.");
        PyErr_Print();
        return;
    }

    asig_status status = ASIG_OK;
    if (self->pending_size)
    {
        status = asig_pv_anal_set_size(&self->dsp, self->pending_size, self->pending_overlaps);
        if (status == ASIG_OK)
        {
            self->pending_size = self->pending_overlaps = 0;
        }
    }

    if (status == ASIG_OK && self->pending_input.object)
    {
        status = asig_pv_anal_set_input(&self->dsp, self->pending_input.stream->core);
        if (status == ASIG_OK)
        {
            AsigParameter previous = self->input;
            self->input = self->pending_input;
            self->pending_input = (AsigParameter){NULL, NULL};
            Asig_ClearParameter(&previous);
        }
    }

    if (status == ASIG_OK)
    {
        self->processing = 1;
        status = asig_pv_anal_process(&self->dsp);
        self->processing = 0;
    }
    else { self->dsp.base.pv.valid = 0; }
    pv_report(&self->last_status, status);
}

static int PVAnal_traverse(PVAnal *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->pending_input.object);
    Py_VISIT(self->pending_input.stream);
    Py_VISIT(self->pv_stream);
    Py_VISIT(self->callback);
    return 0;
}

static int PVAnal_clear(PVAnal *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    PVStream_detach(self->pv_stream);
    asig_pv_anal_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->pending_input);
    Py_CLEAR(self->pv_stream);
    Py_CLEAR(self->callback);
    Py_CLEAR(self->server);
    return 0;
}

static void PVAnal_dealloc(PVAnal *self)
{
    pyo_GC_UNTRACK(self);
    PVAnal_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *PVAnal_setCallback(PVAnal *self, PyObject *arg)
{
    if (!arg || (arg != Py_None && !PyCallable_Check(arg)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a callable or None.");
        return NULL;
    }

    Py_INCREF(arg);
    Py_XSETREF(self->callback, arg);
    Py_RETURN_NONE;
}

static PyObject *PVAnal_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *callback = Py_None;
    int size = 1024, overlaps = 4, wintype = 2;
    static char *keywords[] = {"input", "size", "olaps", "wintype", "callback", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|iiiO", keywords, &input, &size, &overlaps, &wintype, &callback))
    {
        return NULL;
    }

    size = pv_power_of_two(size);
    if (!size)
    {
        return NULL;
    }

    PVAnal *self = (PVAnal *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (pv_audio_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_status status = asig_pv_anal_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        size,
        overlaps,
        (asig_window_type)wintype,
        NULL
    );
    if (pv_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    PyObject *result = PVAnal_setCallback(self, callback);
    if (!result)
    {
        Py_DECREF(self);
        return NULL;
    }

    Py_DECREF(result);
    self->pv_stream = pv_output(&self->dsp.base.pv, (PyObject *)self);
    if (!self->pv_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_pv_anal_set_frame_hook(&self->dsp, PVAnal_frame, self);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(PVAnal_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    return (PyObject *)self;
}

static PyObject *PVAnal_setSize(PVAnal *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (value > INT_MAX || value < 1)
    {
        PyErr_SetString(PyExc_ValueError, "Invalid FFT size.");
        return NULL;
    }

    int size = pv_power_of_two((int)value);
    int overlaps = self->pending_overlaps ? self->pending_overlaps : self->dsp.overlaps;
    if (!size)
    {
        return NULL;
    }

    if (!asig_pv_stream_size_is_valid(self->dsp.base.bufsize, size, overlaps))
    {
        pv_error(ASIG_INVALID_ARGUMENT);
        return NULL;
    }

    if (self->processing)
    {
        self->pending_size = size;
        self->pending_overlaps = overlaps;
    }
    else if (pv_error(asig_pv_anal_set_size(&self->dsp, size, overlaps)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *PVAnal_setOverlaps(PVAnal *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (value > INT_MAX || value < 1)
    {
        PyErr_SetString(PyExc_ValueError, "Invalid overlap count.");
        return NULL;
    }

    int overlaps = pv_power_of_two((int)value);
    int size = self->pending_size ? self->pending_size : self->dsp.size;
    if (!overlaps)
    {
        return NULL;
    }

    if (!asig_pv_stream_size_is_valid(self->dsp.base.bufsize, size, overlaps))
    {
        pv_error(ASIG_INVALID_ARGUMENT);
        return NULL;
    }

    if (self->processing)
    {
        self->pending_size = size;
        self->pending_overlaps = overlaps;
    }
    else if (pv_error(asig_pv_anal_set_size(&self->dsp, size, overlaps)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *PVAnal_setWinType(PVAnal *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (value < INT_MIN || value > INT_MAX)
    {
        PyErr_SetString(PyExc_OverflowError, "Window selector exceeds C int range.");
        return NULL;
    }

    if (pv_error(asig_pv_anal_set_window(&self->dsp, (asig_window_type)value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *PVAnal_get_input(PVAnal *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->input, 0);
}

static int PVAnal_set_input(PVAnal *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete analysis input.");
        return -1;
    }

    AsigParameter next = {NULL, NULL};
    if (pv_audio_input(&next, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (self->processing)
    {
        AsigParameter previous = self->pending_input;
        self->pending_input = next;
        Asig_ClearParameter(&previous);
    }
    else
    {
        if (pv_error(asig_pv_anal_set_input(&self->dsp, next.stream->core)) < 0)
        {
            Asig_ClearParameter(&next);
            return -1;
        }

        AsigParameter previous = self->input;
        self->input = next;
        Asig_ClearParameter(&previous);
    }

    return 0;
}

static PyObject *PVAnal_get_size(PVAnal *self, void *closure)
{
    (void)closure;
    return PyLong_FromLong(self->dsp.size);
}

static PyObject *PVAnal_get_overlaps(PVAnal *self, void *closure)
{
    (void)closure;
    return PyLong_FromLong(self->dsp.overlaps);
}

static PyObject *PVAnal_getServer(PVAnal *self)
{
    GET_SERVER
}

static PyObject *PVAnal_getStream(PVAnal *self)
{
    GET_STREAM
}

static PyObject *PVAnal_getPVStream(PVAnal *self)
{
    Py_INCREF(self->pv_stream);
    return (PyObject *)self->pv_stream;
}

static PyObject *PVAnal_play(PVAnal *self, PyObject *args, PyObject *kwds)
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

static PyObject *PVAnal_stop(PVAnal *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

/* Native properties and retained connection owners for PVAnal. */
static PyGetSetDef PVAnal_getset[] = {
    {"input", (getter)PVAnal_get_input, (setter)PVAnal_set_input, NULL, NULL},
    {"size", (getter)PVAnal_get_size, NULL, NULL, NULL},
    {"overlaps", (getter)PVAnal_get_overlaps, NULL, NULL, NULL},
    {NULL}
};

/* Immutable registry identities for PVAnal. */
static PyMemberDef PVAnal_members[] = {
    {"server", T_OBJECT_EX, offsetof(PVAnal, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(PVAnal, stream), READONLY, "Scheduling stream."},
    {"pv_stream", T_OBJECT_EX, offsetof(PVAnal, pv_stream), READONLY, "PV descriptor."},
    {"_pending_size", T_INT, offsetof(PVAnal, pending_size), READONLY, "Deferred FFT size, or zero."},
    {"_pending_overlaps", T_INT, offsetof(PVAnal, pending_overlaps), READONLY, "Deferred overlaps, or zero."},
    {NULL}
};

/* Python methods for PVAnal. */
static PyMethodDef PVAnal_methods[] = {
    {"getServer", (PyCFunction)PVAnal_getServer, METH_NOARGS, "Return server."},
    {"_getStream", (PyCFunction)PVAnal_getStream, METH_NOARGS, "Return scheduling stream."},
    {"_getPVStream", (PyCFunction)PVAnal_getPVStream, METH_NOARGS, "Return spectral descriptor."},
    {"play", (PyCFunction)PVAnal_play, METH_VARARGS | METH_KEYWORDS, "Start processing."},
    {"stop", (PyCFunction)PVAnal_stop, METH_VARARGS | METH_KEYWORDS, "Stop processing."},
    {"setSize", (PyCFunction)PVAnal_setSize, METH_O, "Update native processing."},
    {"setOverlaps", (PyCFunction)PVAnal_setOverlaps, METH_O, "Update native processing."},
    {"setWinType", (PyCFunction)PVAnal_setWinType, METH_O, "Update native processing."},
    {"setCallback", (PyCFunction)PVAnal_setCallback, METH_O, "Update native processing."},
    {NULL}
};

/* Heap type slots for PVAnal. */
static PyType_Slot PVAnalType_slots[] = {
    {Py_tp_dealloc, PVAnal_dealloc},
    {Py_tp_traverse, PVAnal_traverse},
    {Py_tp_clear, PVAnal_clear},
    {Py_tp_methods, PVAnal_methods},
    {Py_tp_members, PVAnal_members},
    {Py_tp_getset, PVAnal_getset},
    {Py_tp_new, PVAnal_new},
    {0, NULL}
};

/* Heap type specification for PVAnal. */
static PyType_Spec PVAnalType_spec = {
    "_pyo.PVAnal_base", sizeof(PVAnal), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    PVAnalType_slots
};

PyTypeObject *PyoCreatePVAnalType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &PVAnalType_spec, NULL);
}

/* Python-owned connections around native PVSynth state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    PVStream *input_stream;
    asig_pv_synth dsp;
    asig_status last_status;
} PVSynth;

static void PVSynth_compute(PVSynth *self)
{
    asig_status status = asig_pv_synth_prepare_input(&self->dsp, self->input_stream->core);
    if (status == ASIG_OK)
    {
        status = asig_pv_synth_process(&self->dsp);
    }
    else { memset(self->dsp.base.data, 0, (size_t)self->dsp.base.bufsize * sizeof(*self->dsp.base.data)); }
    pv_report(&self->last_status, status);
}

static int PVSynth_traverse(PVSynth *self, visitproc visit, void *arg)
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

static int PVSynth_clear(PVSynth *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_pv_synth_destroy(&self->dsp);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);
    return 0;
}

static void PVSynth_dealloc(PVSynth *self)
{
    pyo_GC_UNTRACK(self);
    PVSynth_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *PVSynth_setMul(PVSynth *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *PVSynth_get_mul(PVSynth *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int PVSynth_set_mul(PVSynth *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete PV parameters.");
        return -1;
    }

    PyObject *result = PVSynth_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *PVSynth_setAdd(PVSynth *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *PVSynth_get_add(PVSynth *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int PVSynth_set_add(PVSynth *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete PV parameters.");
        return -1;
    }

    PyObject *result = PVSynth_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *PVSynth_setSub(PVSynth *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *PVSynth_setDiv(PVSynth *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *PVSynth_setInput(PVSynth *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete PV input.");
        return NULL;
    }

    PVStream *next = PVStream_fromObject(arg, self->dsp.base.sr, self->dsp.base.bufsize);
    if (!next)
    {
        return NULL;
    }

    if (pv_error(asig_pv_synth_prepare_input(&self->dsp, next->core)) < 0)
    {
        Py_DECREF(next);
        return NULL;
    }

    Py_INCREF(arg);
    PyObject *previous = self->input;
    PVStream *previous_stream = self->input_stream;
    self->input = arg;
    self->input_stream = next;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVSynth_get_input(PVSynth *self, void *closure)
{
    (void)closure;
    Py_INCREF(self->input);
    return self->input;
}

static int PVSynth_set_input(PVSynth *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVSynth_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *PVSynth_setWinType(PVSynth *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (value < INT_MIN || value > INT_MAX)
    {
        PyErr_SetString(PyExc_OverflowError, "Window selector exceeds C int range.");
        return NULL;
    }

    if (pv_error(asig_pv_synth_set_window(&self->dsp, (asig_window_type)value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *PVSynth_out(PVSynth *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *PVSynth_multiply(PVSynth *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *PVSynth_add(PVSynth *self, PyObject *arg)
{
    ADD
}

static PyObject *PVSynth_sub(PVSynth *self, PyObject *arg)
{
    SUB
}

static PyObject *PVSynth_div(PVSynth *self, PyObject *arg)
{
    DIV
}

static PyObject *PVSynth_inplace_multiply(PVSynth *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *PVSynth_inplace_add(PVSynth *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *PVSynth_inplace_sub(PVSynth *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *PVSynth_inplace_div(PVSynth *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *PVSynth_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    int wintype = 2;
    static char *keywords[] = {"input", "wintype", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|iOO", keywords, &input, &wintype, &mul, &add))
    {
        return NULL;
    }

    PVSynth *self = (PVSynth *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_stream = PVStream_fromObject(
        input,
        asig_server_get_sample_rate(server),
        asig_server_get_buffer_size(server)
    );
    if (!self->input_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    Py_INCREF(input);
    self->input = input;
    asig_status status = asig_pv_synth_init_from_server(
        &self->dsp,
        server,
        self->input_stream->core,
        (asig_window_type)wintype,
        NULL
    );
    if (pv_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (mul)
    {
        PyObject *result = PVSynth_setMul(self, mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = PVSynth_setAdd(self, add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(PVSynth_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    return (PyObject *)self;
}

static PyObject *PVSynth_getServer(PVSynth *self)
{
    GET_SERVER
}

static PyObject *PVSynth_getStream(PVSynth *self)
{
    GET_STREAM
}

static PyObject *PVSynth_play(PVSynth *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *PVSynth_stop(PVSynth *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

/* Native properties and retained connection owners for PVSynth. */
static PyGetSetDef PVSynth_getset[] = {
    {"input", (getter)PVSynth_get_input, (setter)PVSynth_set_input, NULL, NULL},
    {"mul", (getter)PVSynth_get_mul, (setter)PVSynth_set_mul, NULL, NULL},
    {"add", (getter)PVSynth_get_add, (setter)PVSynth_set_add, NULL, NULL},
    {NULL}
};

/* Immutable registry identities for PVSynth. */
static PyMemberDef PVSynth_members[] = {
    {"server", T_OBJECT_EX, offsetof(PVSynth, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(PVSynth, stream), READONLY, "Scheduling stream."},
    {NULL}
};

/* Python methods for PVSynth. */
static PyMethodDef PVSynth_methods[] = {
    {"getServer", (PyCFunction)PVSynth_getServer, METH_NOARGS, "Return server."},
    {"_getStream", (PyCFunction)PVSynth_getStream, METH_NOARGS, "Return scheduling stream."},
    {"play", (PyCFunction)PVSynth_play, METH_VARARGS | METH_KEYWORDS, "Start processing."},
    {"stop", (PyCFunction)PVSynth_stop, METH_VARARGS | METH_KEYWORDS, "Stop processing."},
    {"setMul", (PyCFunction)PVSynth_setMul, METH_O, "Update native processing."},
    {"setAdd", (PyCFunction)PVSynth_setAdd, METH_O, "Update native processing."},
    {"setSub", (PyCFunction)PVSynth_setSub, METH_O, "Update native processing."},
    {"setDiv", (PyCFunction)PVSynth_setDiv, METH_O, "Update native processing."},
    {"setInput", (PyCFunction)PVSynth_setInput, METH_O, "Update native processing."},
    {"setWinType", (PyCFunction)PVSynth_setWinType, METH_O, "Update native processing."},
    {"out", (PyCFunction)PVSynth_out, METH_VARARGS | METH_KEYWORDS, "Update native processing."},
    {NULL}
};

/* Heap type slots for PVSynth. */
static PyType_Slot PVSynthType_slots[] = {
    {Py_tp_dealloc, PVSynth_dealloc},
    {Py_tp_traverse, PVSynth_traverse},
    {Py_tp_clear, PVSynth_clear},
    {Py_tp_methods, PVSynth_methods},
    {Py_tp_members, PVSynth_members},
    {Py_tp_getset, PVSynth_getset},
    {Py_tp_new, PVSynth_new},
    {Py_nb_add, PVSynth_add},
    {Py_nb_subtract, PVSynth_sub},
    {Py_nb_multiply, PVSynth_multiply},
    {Py_nb_true_divide, PVSynth_div},
    {Py_nb_inplace_add, PVSynth_inplace_add},
    {Py_nb_inplace_subtract, PVSynth_inplace_sub},
    {Py_nb_inplace_multiply, PVSynth_inplace_multiply},
    {Py_nb_inplace_true_divide, PVSynth_inplace_div},
    {0, NULL}
};

/* Heap type specification for PVSynth. */
static PyType_Spec PVSynthType_spec = {
    "_pyo.PVSynth_base", sizeof(PVSynth), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    PVSynthType_slots
};

PyTypeObject *PyoCreatePVSynthType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &PVSynthType_spec, NULL);
}

/*****************/
/**** PVAddSynth ****/
/*****************/
/* Python provider ownership and concrete native PVAddSynth state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    PVStream *input_stream;
    AsigParameter pitch;
    asig_pv_add_synth dsp;
    asig_status last_status;
} PVAddSynth;

static void PVAddSynth_compute(PVAddSynth *self)
{
    asig_status status = asig_pv_add_synth_prepare_input(&self->dsp, self->input_stream->core);
    if (status == ASIG_OK)
    {
        status = asig_pv_add_synth_process(&self->dsp);
    }
    else
    {
        memset(self->dsp.base.data,0,(size_t)self->dsp.base.bufsize*sizeof(asig_sample));
    }

    pv_report(&self->last_status,status);
}

static int PVAddSynth_traverse(PVAddSynth *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->pitch.object);
    Py_VISIT(self->pitch.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int PVAddSynth_clear(PVAddSynth *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_pv_add_synth_destroy(&self->dsp);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->pitch);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void PVAddSynth_dealloc(PVAddSynth *self)
{
    pyo_GC_UNTRACK(self);
    PVAddSynth_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *PVAddSynth_getServer(PVAddSynth *self)
{
    GET_SERVER
}

static PyObject *PVAddSynth_getStream(PVAddSynth *self)
{
    GET_STREAM
}

static PyObject *PVAddSynth_play(PVAddSynth *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject *PVAddSynth_stop(PVAddSynth *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject *PVAddSynth_setMul(PVAddSynth *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *PVAddSynth_setAdd(PVAddSynth *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *PVAddSynth_setDiv(PVAddSynth *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *PVAddSynth_setSub(PVAddSynth *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *PVAddSynth_multiply(PVAddSynth *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *PVAddSynth_add(PVAddSynth *self, PyObject *arg)
{
    ADD
}

static PyObject *PVAddSynth_sub(PVAddSynth *self, PyObject *arg)
{
    SUB
}

static PyObject *PVAddSynth_div(PVAddSynth *self, PyObject *arg)
{
    DIV
}

static PyObject *PVAddSynth_inplace_multiply(PVAddSynth *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *PVAddSynth_inplace_add(PVAddSynth *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *PVAddSynth_inplace_sub(PVAddSynth *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *PVAddSynth_inplace_div(PVAddSynth *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *PVAddSynth_get_mul(PVAddSynth *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int PVAddSynth_set_mul(PVAddSynth *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = PVAddSynth_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVAddSynth_get_add(PVAddSynth *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int PVAddSynth_set_add(PVAddSynth *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = PVAddSynth_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVAddSynth_out(PVAddSynth *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *PVAddSynth_setInput(PVAddSynth *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete spectral input.");
        return NULL;
    }

    PVStream *replacement = PVStream_fromObject(arg,self->dsp.base.sr,self->dsp.base.bufsize);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_add_synth_prepare_input(&self->dsp,replacement->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->input;
    PVStream *previous_stream = self->input_stream;
    self->input = Py_NewRef(arg);
    self->input_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVAddSynth_get_input(PVAddSynth *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input);
}

static int PVAddSynth_set_input(PVAddSynth *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVAddSynth_setInput(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void PVAddSynth_apply_pitch(void *object, double value, const asig_stream *source)
{
    pv_error(asig_pv_add_synth_set_pitch(object,value,source));
}

static PyObject *PVAddSynth_setPitch(PVAddSynth *self, PyObject *arg)
{
    return Asig_SetParameter(arg,&self->pitch,PVAddSynth_apply_pitch,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *PVAddSynth_get_pitch(PVAddSynth *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->pitch,self->dsp.pitch);
}

static int PVAddSynth_set_pitch(PVAddSynth *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete PV controls.");
        return -1;
    }

    PyObject *result = PVAddSynth_setPitch(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVAddSynth_setNum(PVAddSynth *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (value < INT_MIN || value > INT_MAX)
    {
        PyErr_SetString(PyExc_OverflowError,"Partial configuration exceeds int range.");
        return NULL;
    }

    if (pv_error(asig_pv_add_synth_set_partials(&self->dsp,(int)value, self->dsp.first, self->dsp.inc)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *PVAddSynth_setFirst(PVAddSynth *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (value < INT_MIN || value > INT_MAX)
    {
        PyErr_SetString(PyExc_OverflowError,"Partial configuration exceeds int range.");
        return NULL;
    }

    if (pv_error(asig_pv_add_synth_set_partials(&self->dsp,self->dsp.num, (int)value, self->dsp.inc)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *PVAddSynth_setInc(PVAddSynth *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (value < INT_MIN || value > INT_MAX)
    {
        PyErr_SetString(PyExc_OverflowError,"Partial configuration exceeds int range.");
        return NULL;
    }

    if (pv_error(asig_pv_add_synth_set_partials(&self->dsp,self->dsp.num, self->dsp.first, (int)value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *PVAddSynth_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *pitch = NULL;
    int num = 100;
    int first = 0;
    int inc = 1;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"input", "pitch", "num", "first", "inc", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"O|OiiiOO",keywords,&input, &pitch, &num, &first, &inc, &mul, &add))
    {
        return NULL;
    }

    PVAddSynth *self = (PVAddSynth *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_stream = PVStream_fromObject(input,asig_server_get_sample_rate(server),asig_server_get_buffer_size(
        server
    ));
    if (!self->input_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input = Py_NewRef(input);
    if (pv_error(asig_pv_add_synth_init_from_server(&self->dsp,server,self->input_stream->core, num, first, inc, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (pitch)
    {
        PyObject *result = PVAddSynth_setPitch(self,pitch);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (mul)
    {
        PyObject *result = PVAddSynth_setMul(self,mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = PVAddSynth_setAdd(self,add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(PVAddSynth_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for PVAddSynth. */
static PyGetSetDef PVAddSynth_getset[] = {
    {"mul",(getter)PVAddSynth_get_mul,(setter)PVAddSynth_set_mul,NULL,NULL},
    {"add",(getter)PVAddSynth_get_add,(setter)PVAddSynth_set_add,NULL,NULL},
    {"input",(getter)PVAddSynth_get_input,(setter)PVAddSynth_set_input,NULL,NULL},
    {"pitch",(getter)PVAddSynth_get_pitch,(setter)PVAddSynth_set_pitch,NULL,NULL},
    {NULL}
};

/* Immutable binding identities for PVAddSynth. */
static PyMemberDef PVAddSynth_members[] = {
    {"server",T_OBJECT_EX,offsetof(PVAddSynth,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(PVAddSynth,stream),READONLY,"stream."},
    {NULL}
};

/* Public configuration and scheduling methods for PVAddSynth. */
static PyMethodDef PVAddSynth_methods[] = {
    {"getServer",(PyCFunction)PVAddSynth_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)PVAddSynth_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)PVAddSynth_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)PVAddSynth_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"out",(PyCFunction)PVAddSynth_out,METH_VARARGS | METH_KEYWORDS,"out."},
    {"setMul",(PyCFunction)PVAddSynth_setMul,METH_O,"setMul."},
    {"setAdd",(PyCFunction)PVAddSynth_setAdd,METH_O,"setAdd."},
    {"setSub",(PyCFunction)PVAddSynth_setSub,METH_O,"setSub."},
    {"setDiv",(PyCFunction)PVAddSynth_setDiv,METH_O,"setDiv."},
    {"setInput",(PyCFunction)PVAddSynth_setInput,METH_O,"setInput."},
    {"setPitch",(PyCFunction)PVAddSynth_setPitch,METH_O,"setPitch."},
    {"setNum",(PyCFunction)PVAddSynth_setNum,METH_O,"setNum."},
    {"setFirst",(PyCFunction)PVAddSynth_setFirst,METH_O,"setFirst."},
    {"setInc",(PyCFunction)PVAddSynth_setInc,METH_O,"setInc."},
    {NULL}
};

/* Heap-type lifecycle and protocol for PVAddSynth. */
static PyType_Slot PVAddSynthType_slots[] = {
    {Py_tp_dealloc,PVAddSynth_dealloc},
    {Py_tp_traverse,PVAddSynth_traverse},
    {Py_tp_clear,PVAddSynth_clear},
    {Py_tp_getset,PVAddSynth_getset},
    {Py_tp_members,PVAddSynth_members},
    {Py_tp_methods,PVAddSynth_methods},
    {Py_tp_new,PVAddSynth_new},
    {Py_nb_multiply,PVAddSynth_multiply},
    {Py_nb_add,PVAddSynth_add},
    {Py_nb_subtract,PVAddSynth_sub},
    {Py_nb_true_divide,PVAddSynth_div},
    {Py_nb_inplace_multiply,PVAddSynth_inplace_multiply},
    {Py_nb_inplace_add,PVAddSynth_inplace_add},
    {Py_nb_inplace_subtract,PVAddSynth_inplace_sub},
    {Py_nb_inplace_true_divide,PVAddSynth_inplace_div},
    {0,NULL}
};

/* Public base-object identity for PVAddSynth. */
static PyType_Spec PVAddSynthType_spec = {
    "_pyo.PVAddSynth_base",sizeof(PVAddSynth),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,PVAddSynthType_slots
};

PyTypeObject *PyoCreatePVAddSynthType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&PVAddSynthType_spec,NULL);
}

/*****************/
/** PVTranspose **/
/*****************/
/* Python provider ownership and concrete native PVTranspose state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PVStream *pv_stream;
    PyObject *input;
    PVStream *input_stream;
    AsigParameter transpo;
    asig_pv_transpose dsp;
    asig_status last_status;
} PVTranspose;

static void PVTranspose_compute(PVTranspose *self)
{
    asig_status status = asig_pv_transpose_prepare_input(&self->dsp, self->input_stream->core);
    if (status == ASIG_OK)
    {
        status = asig_pv_transpose_process(&self->dsp);
    }
    else
    {
        self->dsp.base.pv.valid = 0;
    }

    pv_report(&self->last_status,status);
}

static int PVTranspose_traverse(PVTranspose *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->pv_stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->transpo.object);
    Py_VISIT(self->transpo.stream);

    return 0;
}

static int PVTranspose_clear(PVTranspose *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    PVStream_detach(self->pv_stream);
    asig_pv_transpose_destroy(&self->dsp);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->transpo);
    Py_CLEAR(self->pv_stream);
    Py_CLEAR(self->server);

    return 0;
}

static void PVTranspose_dealloc(PVTranspose *self)
{
    pyo_GC_UNTRACK(self);
    PVTranspose_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *PVTranspose_getServer(PVTranspose *self)
{
    GET_SERVER
}

static PyObject *PVTranspose_getStream(PVTranspose *self)
{
    GET_STREAM
}

static PyObject *PVTranspose_getPVStream(PVTranspose *self)
{
    return Py_NewRef(self->pv_stream);
}

static PyObject *PVTranspose_play(PVTranspose *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );

    return result;
}

static PyObject *PVTranspose_stop(PVTranspose *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream,self->dsp.base.sr,self->dsp.base.bufsize,args,kwds);
}

static PyObject *PVTranspose_setInput(PVTranspose *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete spectral input.");
        return NULL;
    }

    PVStream *replacement = PVStream_fromObject(arg,self->dsp.base.sr,self->dsp.base.bufsize);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_transpose_prepare_input(&self->dsp,replacement->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->input;
    PVStream *previous_stream = self->input_stream;
    self->input = Py_NewRef(arg);
    self->input_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVTranspose_get_input(PVTranspose *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input);
}

static int PVTranspose_set_input(PVTranspose *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVTranspose_setInput(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void PVTranspose_apply_transpo(void *object, double value, const asig_stream *source)
{
    pv_error(asig_pv_transpose_set_transpo(object,value,source));
}

static PyObject *PVTranspose_setTranspo(PVTranspose *self, PyObject *arg)
{
    return Asig_SetParameter(arg,&self->transpo,PVTranspose_apply_transpo,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *PVTranspose_get_transpo(PVTranspose *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->transpo,self->dsp.transpo);
}

static int PVTranspose_set_transpo(PVTranspose *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete PV controls.");
        return -1;
    }

    PyObject *result = PVTranspose_setTranspo(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVTranspose_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *transpo = NULL;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"input", "transpo", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"O|O",keywords,&input, &transpo))
    {
        return NULL;
    }

    PVTranspose *self = (PVTranspose *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_stream = PVStream_fromObject(input,asig_server_get_sample_rate(server),asig_server_get_buffer_size(
        server
    ));
    if (!self->input_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input = Py_NewRef(input);
    if (pv_error(asig_pv_transpose_init_from_server(&self->dsp,server,self->input_stream->core, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->pv_stream = pv_output(&self->dsp.base.pv,(PyObject *)self);
    if (!self->pv_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (transpo)
    {
        PyObject *result = PVTranspose_setTranspo(self,transpo);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(PVTranspose_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for PVTranspose. */
static PyGetSetDef PVTranspose_getset[] = {
    {"input",(getter)PVTranspose_get_input,(setter)PVTranspose_set_input,NULL,NULL},
    {"transpo",(getter)PVTranspose_get_transpo,(setter)PVTranspose_set_transpo,NULL,NULL},
    {NULL}
};

/* Immutable binding identities for PVTranspose. */
static PyMemberDef PVTranspose_members[] = {
    {"server",T_OBJECT_EX,offsetof(PVTranspose,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(PVTranspose,stream),READONLY,"stream."},
    {"pv_stream",T_OBJECT_EX,offsetof(PVTranspose,pv_stream),READONLY,"pv_stream."},
    {NULL}
};

/* Public configuration and scheduling methods for PVTranspose. */
static PyMethodDef PVTranspose_methods[] = {
    {"getServer",(PyCFunction)PVTranspose_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)PVTranspose_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)PVTranspose_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)PVTranspose_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"_getPVStream",(PyCFunction)PVTranspose_getPVStream,METH_NOARGS,"_getPVStream."},
    {"setInput",(PyCFunction)PVTranspose_setInput,METH_O,"setInput."},
    {"setTranspo",(PyCFunction)PVTranspose_setTranspo,METH_O,"setTranspo."},
    {NULL}
};

/* Heap-type lifecycle and protocol for PVTranspose. */
static PyType_Slot PVTransposeType_slots[] = {
    {Py_tp_dealloc,PVTranspose_dealloc},
    {Py_tp_traverse,PVTranspose_traverse},
    {Py_tp_clear,PVTranspose_clear},
    {Py_tp_getset,PVTranspose_getset},
    {Py_tp_members,PVTranspose_members},
    {Py_tp_methods,PVTranspose_methods},
    {Py_tp_new,PVTranspose_new},
    {0,NULL}
};

/* Public base-object identity for PVTranspose. */
static PyType_Spec PVTransposeType_spec = {
    "_pyo.PVTranspose_base",sizeof(PVTranspose),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,PVTransposeType_slots
};

PyTypeObject *PyoCreatePVTransposeType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&PVTransposeType_spec,NULL);
}

/* Python-owned connections around native PVVerb state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PVStream *pv_stream;
    AsigParameter revtime;
    AsigParameter damp;
    PyObject *input;
    PVStream *input_stream;
    asig_pv_verb dsp;
    asig_status last_status;
} PVVerb;

static void PVVerb_compute(PVVerb *self)
{
    asig_status status = asig_pv_verb_prepare_input(&self->dsp, self->input_stream->core);
    if (status == ASIG_OK)
    {
        status = asig_pv_verb_process(&self->dsp);
    }
    else { self->dsp.base.pv.valid = 0; }
    pv_report(&self->last_status, status);
}

static int PVVerb_traverse(PVVerb *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->revtime.object);
    Py_VISIT(self->revtime.stream);
    Py_VISIT(self->damp.object);
    Py_VISIT(self->damp.stream);
    Py_VISIT(self->pv_stream);
    return 0;
}

static int PVVerb_clear(PVVerb *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    PVStream_detach(self->pv_stream);
    asig_pv_verb_destroy(&self->dsp);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->revtime);
    Asig_ClearParameter(&self->damp);
    Py_CLEAR(self->pv_stream);
    Py_CLEAR(self->server);
    return 0;
}

static void PVVerb_dealloc(PVVerb *self)
{
    pyo_GC_UNTRACK(self);
    PVVerb_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static void PVVerb_revtime_setter(void *object, double value, const asig_stream *source)
{
    asig_pv_verb_set_revtime(object, value, source);
}

static PyObject *PVVerb_setRevtime(PVVerb *self, PyObject *arg)
{
    return Asig_SetParameter(
        arg,
        &self->revtime,
        PVVerb_revtime_setter,
        &self->dsp,
        self->dsp.base.bufsize
    );
}

static PyObject *PVVerb_get_revtime(PVVerb *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->revtime, self->dsp.revtime);
}

static int PVVerb_set_revtime(PVVerb *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete PV parameters.");
        return -1;
    }

    PyObject *result = PVVerb_setRevtime(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static void PVVerb_damp_setter(void *object, double value, const asig_stream *source)
{
    asig_pv_verb_set_damp(object, value, source);
}

static PyObject *PVVerb_setDamp(PVVerb *self, PyObject *arg)
{
    return Asig_SetParameter(
        arg,
        &self->damp,
        PVVerb_damp_setter,
        &self->dsp,
        self->dsp.base.bufsize
    );
}

static PyObject *PVVerb_get_damp(PVVerb *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->damp, self->dsp.damp);
}

static int PVVerb_set_damp(PVVerb *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete PV parameters.");
        return -1;
    }

    PyObject *result = PVVerb_setDamp(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *PVVerb_setInput(PVVerb *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete PV input.");
        return NULL;
    }

    PVStream *next = PVStream_fromObject(arg, self->dsp.base.sr, self->dsp.base.bufsize);
    if (!next)
    {
        return NULL;
    }

    if (pv_error(asig_pv_verb_prepare_input(&self->dsp, next->core)) < 0)
    {
        Py_DECREF(next);
        return NULL;
    }

    Py_INCREF(arg);
    PyObject *previous = self->input;
    PVStream *previous_stream = self->input_stream;
    self->input = arg;
    self->input_stream = next;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVVerb_get_input(PVVerb *self, void *closure)
{
    (void)closure;
    Py_INCREF(self->input);
    return self->input;
}

static int PVVerb_set_input(PVVerb *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVVerb_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *PVVerb_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *revtime = NULL, *damp = NULL;
    static char *keywords[] = {"input", "revtime", "damp", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OO", keywords, &input, &revtime, &damp))
    {
        return NULL;
    }

    PVVerb *self = (PVVerb *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_stream = PVStream_fromObject(
        input,
        asig_server_get_sample_rate(server),
        asig_server_get_buffer_size(server)
    );
    if (!self->input_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    Py_INCREF(input);
    self->input = input;
    asig_status status = asig_pv_verb_init_from_server(&self->dsp, server, self->input_stream->core,
        NULL);
    if (pv_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->pv_stream = pv_output(&self->dsp.base.pv, (PyObject *)self);
    if (!self->pv_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (revtime)
    {
        PyObject *result = PVVerb_setRevtime(self, revtime);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (damp)
    {
        PyObject *result = PVVerb_setDamp(self, damp);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(PVVerb_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    return (PyObject *)self;
}

static PyObject *PVVerb_getServer(PVVerb *self)
{
    GET_SERVER
}

static PyObject *PVVerb_getStream(PVVerb *self)
{
    GET_STREAM
}

static PyObject *PVVerb_getPVStream(PVVerb *self)
{
    Py_INCREF(self->pv_stream);
    return (PyObject *)self->pv_stream;
}

static PyObject *PVVerb_play(PVVerb *self, PyObject *args, PyObject *kwds)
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

static PyObject *PVVerb_stop(PVVerb *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

/* Native properties and retained connection owners for PVVerb. */
static PyGetSetDef PVVerb_getset[] = {
    {"input", (getter)PVVerb_get_input, (setter)PVVerb_set_input, NULL, NULL},
    {"revtime", (getter)PVVerb_get_revtime, (setter)PVVerb_set_revtime, NULL, NULL},
    {"damp", (getter)PVVerb_get_damp, (setter)PVVerb_set_damp, NULL, NULL},
    {NULL}
};

/* Immutable registry identities for PVVerb. */
static PyMemberDef PVVerb_members[] = {
    {"server", T_OBJECT_EX, offsetof(PVVerb, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(PVVerb, stream), READONLY, "Scheduling stream."},
    {"pv_stream", T_OBJECT_EX, offsetof(PVVerb, pv_stream), READONLY, "PV descriptor."},
    {NULL}
};

/* Python methods for PVVerb. */
static PyMethodDef PVVerb_methods[] = {
    {"getServer", (PyCFunction)PVVerb_getServer, METH_NOARGS, "Return server."},
    {"_getStream", (PyCFunction)PVVerb_getStream, METH_NOARGS, "Return scheduling stream."},
    {"_getPVStream", (PyCFunction)PVVerb_getPVStream, METH_NOARGS, "Return spectral descriptor."},
    {"play", (PyCFunction)PVVerb_play, METH_VARARGS | METH_KEYWORDS, "Start processing."},
    {"stop", (PyCFunction)PVVerb_stop, METH_VARARGS | METH_KEYWORDS, "Stop processing."},
    {"setRevtime", (PyCFunction)PVVerb_setRevtime, METH_O, "Update native processing."},
    {"setDamp", (PyCFunction)PVVerb_setDamp, METH_O, "Update native processing."},
    {"setInput", (PyCFunction)PVVerb_setInput, METH_O, "Update native processing."},
    {NULL}
};

/* Heap type slots for PVVerb. */
static PyType_Slot PVVerbType_slots[] = {
    {Py_tp_dealloc, PVVerb_dealloc},
    {Py_tp_traverse, PVVerb_traverse},
    {Py_tp_clear, PVVerb_clear},
    {Py_tp_methods, PVVerb_methods},
    {Py_tp_members, PVVerb_members},
    {Py_tp_getset, PVVerb_getset},
    {Py_tp_new, PVVerb_new},
    {0, NULL}
};

/* Heap type specification for PVVerb. */
static PyType_Spec PVVerbType_spec = {
    "_pyo.PVVerb_base", sizeof(PVVerb), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    PVVerbType_slots
};

PyTypeObject *PyoCreatePVVerbType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &PVVerbType_spec, NULL);
}

/*****************/
/** PVGate **/
/*****************/
/* Python provider ownership and concrete native PVGate state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PVStream *pv_stream;
    PyObject *input;
    PVStream *input_stream;
    AsigParameter thresh;
    AsigParameter damp;
    asig_pv_gate dsp;
    asig_status last_status;
} PVGate;

static void PVGate_compute(PVGate *self)
{
    asig_status status = asig_pv_gate_prepare_input(&self->dsp, self->input_stream->core);
    if (status == ASIG_OK)
    {
        status = asig_pv_gate_process(&self->dsp);
    }
    else
    {
        self->dsp.base.pv.valid = 0;
    }

    pv_report(&self->last_status,status);
}

static int PVGate_traverse(PVGate *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->pv_stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->thresh.object);
    Py_VISIT(self->thresh.stream);
    Py_VISIT(self->damp.object);
    Py_VISIT(self->damp.stream);

    return 0;
}

static int PVGate_clear(PVGate *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    PVStream_detach(self->pv_stream);
    asig_pv_gate_destroy(&self->dsp);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->thresh);
    Asig_ClearParameter(&self->damp);
    Py_CLEAR(self->pv_stream);
    Py_CLEAR(self->server);

    return 0;
}

static void PVGate_dealloc(PVGate *self)
{
    pyo_GC_UNTRACK(self);
    PVGate_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *PVGate_getServer(PVGate *self)
{
    GET_SERVER
}

static PyObject *PVGate_getStream(PVGate *self)
{
    GET_STREAM
}

static PyObject *PVGate_getPVStream(PVGate *self)
{
    return Py_NewRef(self->pv_stream);
}

static PyObject *PVGate_play(PVGate *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );

    return result;
}

static PyObject *PVGate_stop(PVGate *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream,self->dsp.base.sr,self->dsp.base.bufsize,args,kwds);
}

static PyObject *PVGate_setInput(PVGate *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete spectral input.");
        return NULL;
    }

    PVStream *replacement = PVStream_fromObject(arg,self->dsp.base.sr,self->dsp.base.bufsize);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_gate_prepare_input(&self->dsp,replacement->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->input;
    PVStream *previous_stream = self->input_stream;
    self->input = Py_NewRef(arg);
    self->input_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVGate_get_input(PVGate *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input);
}

static int PVGate_set_input(PVGate *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVGate_setInput(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void PVGate_apply_thresh(void *object, double value, const asig_stream *source)
{
    pv_error(asig_pv_gate_set_thresh(object,value,source));
}

static PyObject *PVGate_setThresh(PVGate *self, PyObject *arg)
{
    return Asig_SetParameter(arg,&self->thresh,PVGate_apply_thresh,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *PVGate_get_thresh(PVGate *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->thresh,self->dsp.thresh);
}

static int PVGate_set_thresh(PVGate *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete PV controls.");
        return -1;
    }

    PyObject *result = PVGate_setThresh(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void PVGate_apply_damp(void *object, double value, const asig_stream *source)
{
    pv_error(asig_pv_gate_set_damp(object,value,source));
}

static PyObject *PVGate_setDamp(PVGate *self, PyObject *arg)
{
    return Asig_SetParameter(arg,&self->damp,PVGate_apply_damp,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *PVGate_get_damp(PVGate *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->damp,self->dsp.damp);
}

static int PVGate_set_damp(PVGate *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete PV controls.");
        return -1;
    }

    PyObject *result = PVGate_setDamp(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVGate_setInverse(PVGate *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (value < INT_MIN || value > INT_MAX)
    {
        PyErr_SetString(PyExc_OverflowError,"PV mode exceeds int range.");
        return NULL;
    }

    if (pv_error(asig_pv_gate_set_inverse(&self->dsp,(int)value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *PVGate_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *thresh = NULL;
    PyObject *damp = NULL;
    int inverse = 0;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"input", "thresh", "damp", "inverse", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"O|OOi",keywords,&input, &thresh, &damp, &inverse))
    {
        return NULL;
    }

    PVGate *self = (PVGate *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_stream = PVStream_fromObject(input,asig_server_get_sample_rate(server),asig_server_get_buffer_size(
        server
    ));
    if (!self->input_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input = Py_NewRef(input);
    if (pv_error(asig_pv_gate_init_from_server(&self->dsp,server,self->input_stream->core, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->pv_stream = pv_output(&self->dsp.base.pv,(PyObject *)self);
    if (!self->pv_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (thresh)
    {
        PyObject *result = PVGate_setThresh(self,thresh);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (damp)
    {
        PyObject *result = PVGate_setDamp(self,damp);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    asig_pv_gate_set_inverse(&self->dsp,inverse);
    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(PVGate_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for PVGate. */
static PyGetSetDef PVGate_getset[] = {
    {"input",(getter)PVGate_get_input,(setter)PVGate_set_input,NULL,NULL},
    {"thresh",(getter)PVGate_get_thresh,(setter)PVGate_set_thresh,NULL,NULL},
    {"damp",(getter)PVGate_get_damp,(setter)PVGate_set_damp,NULL,NULL},
    {NULL}
};

/* Immutable binding identities for PVGate. */
static PyMemberDef PVGate_members[] = {
    {"server",T_OBJECT_EX,offsetof(PVGate,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(PVGate,stream),READONLY,"stream."},
    {"pv_stream",T_OBJECT_EX,offsetof(PVGate,pv_stream),READONLY,"pv_stream."},
    {NULL}
};

/* Public configuration and scheduling methods for PVGate. */
static PyMethodDef PVGate_methods[] = {
    {"getServer",(PyCFunction)PVGate_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)PVGate_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)PVGate_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)PVGate_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"_getPVStream",(PyCFunction)PVGate_getPVStream,METH_NOARGS,"_getPVStream."},
    {"setInput",(PyCFunction)PVGate_setInput,METH_O,"setInput."},
    {"setThresh",(PyCFunction)PVGate_setThresh,METH_O,"setThresh."},
    {"setDamp",(PyCFunction)PVGate_setDamp,METH_O,"setDamp."},
    {"setInverse",(PyCFunction)PVGate_setInverse,METH_O,"setInverse."},
    {NULL}
};

/* Heap-type lifecycle and protocol for PVGate. */
static PyType_Slot PVGateType_slots[] = {
    {Py_tp_dealloc,PVGate_dealloc},
    {Py_tp_traverse,PVGate_traverse},
    {Py_tp_clear,PVGate_clear},
    {Py_tp_getset,PVGate_getset},
    {Py_tp_members,PVGate_members},
    {Py_tp_methods,PVGate_methods},
    {Py_tp_new,PVGate_new},
    {0,NULL}
};

/* Public base-object identity for PVGate. */
static PyType_Spec PVGateType_spec = {
    "_pyo.PVGate_base",sizeof(PVGate),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,PVGateType_slots
};

PyTypeObject *PyoCreatePVGateType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&PVGateType_spec,NULL);
}

/*****************/
/** PVCross **/
/*****************/
/* Python provider ownership and concrete native PVCross state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PVStream *pv_stream;
    PyObject *input;
    PVStream *input_stream;
    PyObject *input2;
    PVStream *input2_stream;
    AsigParameter fade;
    asig_pv_cross dsp;
    asig_status last_status;
} PVCross;

static void PVCross_compute(PVCross *self)
{
    asig_status status = asig_pv_cross_prepare_input(&self->dsp, self->input_stream->core, self->input2_stream->core);
    if (status == ASIG_OK)
    {
        status = asig_pv_cross_process(&self->dsp);
    }
    else
    {
        self->dsp.base.pv.valid = 0;
    }

    pv_report(&self->last_status,status);
}

static int PVCross_traverse(PVCross *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->pv_stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->input2);
    Py_VISIT(self->input2_stream);
    Py_VISIT(self->fade.object);
    Py_VISIT(self->fade.stream);

    return 0;
}

static int PVCross_clear(PVCross *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    PVStream_detach(self->pv_stream);
    asig_pv_cross_destroy(&self->dsp);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Py_CLEAR(self->input2_stream);
    Py_CLEAR(self->input2);
    Asig_ClearParameter(&self->fade);
    Py_CLEAR(self->pv_stream);
    Py_CLEAR(self->server);

    return 0;
}

static void PVCross_dealloc(PVCross *self)
{
    pyo_GC_UNTRACK(self);
    PVCross_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *PVCross_getServer(PVCross *self)
{
    GET_SERVER
}

static PyObject *PVCross_getStream(PVCross *self)
{
    GET_STREAM
}

static PyObject *PVCross_getPVStream(PVCross *self)
{
    return Py_NewRef(self->pv_stream);
}

static PyObject *PVCross_play(PVCross *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );

    return result;
}

static PyObject *PVCross_stop(PVCross *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream,self->dsp.base.sr,self->dsp.base.bufsize,args,kwds);
}

static PyObject *PVCross_setInput(PVCross *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete spectral input.");
        return NULL;
    }

    PVStream *replacement = PVStream_fromObject(arg,self->dsp.base.sr,self->dsp.base.bufsize);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_cross_prepare_input(&self->dsp,replacement->core, self->input2_stream->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->input;
    PVStream *previous_stream = self->input_stream;
    self->input = Py_NewRef(arg);
    self->input_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVCross_get_input(PVCross *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input);
}

static int PVCross_set_input(PVCross *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVCross_setInput(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVCross_setInput2(PVCross *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete spectral input.");
        return NULL;
    }

    PVStream *replacement = PVStream_fromObject(arg,self->dsp.base.sr,self->dsp.base.bufsize);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_cross_prepare_input(&self->dsp,self->input_stream->core, replacement->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->input2;
    PVStream *previous_stream = self->input2_stream;
    self->input2 = Py_NewRef(arg);
    self->input2_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVCross_get_input2(PVCross *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input2);
}

static int PVCross_set_input2(PVCross *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVCross_setInput2(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void PVCross_apply_fade(void *object, double value, const asig_stream *source)
{
    pv_error(asig_pv_cross_set_fade(object,value,source));
}

static PyObject *PVCross_setFade(PVCross *self, PyObject *arg)
{
    return Asig_SetParameter(arg,&self->fade,PVCross_apply_fade,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *PVCross_get_fade(PVCross *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->fade,self->dsp.fade);
}

static int PVCross_set_fade(PVCross *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete PV controls.");
        return -1;
    }

    PyObject *result = PVCross_setFade(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVCross_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *input2;
    PyObject *fade = NULL;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"input", "input2", "fade", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"OO|O",keywords,&input, &input2, &fade))
    {
        return NULL;
    }

    PVCross *self = (PVCross *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_stream = PVStream_fromObject(input,asig_server_get_sample_rate(server),asig_server_get_buffer_size(
        server
    ));
    if (!self->input_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input = Py_NewRef(input);
    self->input2_stream = PVStream_fromObject(input2,asig_server_get_sample_rate(server),asig_server_get_buffer_size(
        server
    ));
    if (!self->input2_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input2 = Py_NewRef(input2);
    if (pv_error(asig_pv_cross_init_from_server(
        &self->dsp,
        server,
        self->input_stream->core,
        self->input2_stream->core,
        NULL
    )) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->pv_stream = pv_output(&self->dsp.base.pv,(PyObject *)self);
    if (!self->pv_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (fade)
    {
        PyObject *result = PVCross_setFade(self,fade);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(PVCross_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for PVCross. */
static PyGetSetDef PVCross_getset[] = {
    {"input",(getter)PVCross_get_input,(setter)PVCross_set_input,NULL,NULL},
    {"input2",(getter)PVCross_get_input2,(setter)PVCross_set_input2,NULL,NULL},
    {"fade",(getter)PVCross_get_fade,(setter)PVCross_set_fade,NULL,NULL},
    {NULL}
};

/* Immutable binding identities for PVCross. */
static PyMemberDef PVCross_members[] = {
    {"server",T_OBJECT_EX,offsetof(PVCross,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(PVCross,stream),READONLY,"stream."},
    {"pv_stream",T_OBJECT_EX,offsetof(PVCross,pv_stream),READONLY,"pv_stream."},
    {NULL}
};

/* Public configuration and scheduling methods for PVCross. */
static PyMethodDef PVCross_methods[] = {
    {"getServer",(PyCFunction)PVCross_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)PVCross_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)PVCross_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)PVCross_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"_getPVStream",(PyCFunction)PVCross_getPVStream,METH_NOARGS,"_getPVStream."},
    {"setInput",(PyCFunction)PVCross_setInput,METH_O,"setInput."},
    {"setInput2",(PyCFunction)PVCross_setInput2,METH_O,"setInput2."},
    {"setFade",(PyCFunction)PVCross_setFade,METH_O,"setFade."},
    {NULL}
};

/* Heap-type lifecycle and protocol for PVCross. */
static PyType_Slot PVCrossType_slots[] = {
    {Py_tp_dealloc,PVCross_dealloc},
    {Py_tp_traverse,PVCross_traverse},
    {Py_tp_clear,PVCross_clear},
    {Py_tp_getset,PVCross_getset},
    {Py_tp_members,PVCross_members},
    {Py_tp_methods,PVCross_methods},
    {Py_tp_new,PVCross_new},
    {0,NULL}
};

/* Public base-object identity for PVCross. */
static PyType_Spec PVCrossType_spec = {
    "_pyo.PVCross_base",sizeof(PVCross),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,PVCrossType_slots
};

PyTypeObject *PyoCreatePVCrossType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&PVCrossType_spec,NULL);
}

/*****************/
/** PVMult **/
/*****************/
/* Python provider ownership and concrete native PVMult state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PVStream *pv_stream;
    PyObject *input;
    PVStream *input_stream;
    PyObject *input2;
    PVStream *input2_stream;
    asig_pv_mult dsp;
    asig_status last_status;
} PVMult;

static void PVMult_compute(PVMult *self)
{
    asig_status status = asig_pv_mult_prepare_input(&self->dsp, self->input_stream->core, self->input2_stream->core);
    if (status == ASIG_OK)
    {
        status = asig_pv_mult_process(&self->dsp);
    }
    else
    {
        self->dsp.base.pv.valid = 0;
    }

    pv_report(&self->last_status,status);
}

static int PVMult_traverse(PVMult *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->pv_stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->input2);
    Py_VISIT(self->input2_stream);

    return 0;
}

static int PVMult_clear(PVMult *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    PVStream_detach(self->pv_stream);
    asig_pv_mult_destroy(&self->dsp);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Py_CLEAR(self->input2_stream);
    Py_CLEAR(self->input2);
    Py_CLEAR(self->pv_stream);
    Py_CLEAR(self->server);

    return 0;
}

static void PVMult_dealloc(PVMult *self)
{
    pyo_GC_UNTRACK(self);
    PVMult_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *PVMult_getServer(PVMult *self)
{
    GET_SERVER
}

static PyObject *PVMult_getStream(PVMult *self)
{
    GET_STREAM
}

static PyObject *PVMult_getPVStream(PVMult *self)
{
    return Py_NewRef(self->pv_stream);
}

static PyObject *PVMult_play(PVMult *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );

    return result;
}

static PyObject *PVMult_stop(PVMult *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream,self->dsp.base.sr,self->dsp.base.bufsize,args,kwds);
}

static PyObject *PVMult_setInput(PVMult *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete spectral input.");
        return NULL;
    }

    PVStream *replacement = PVStream_fromObject(arg,self->dsp.base.sr,self->dsp.base.bufsize);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_mult_prepare_input(&self->dsp,replacement->core, self->input2_stream->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->input;
    PVStream *previous_stream = self->input_stream;
    self->input = Py_NewRef(arg);
    self->input_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVMult_get_input(PVMult *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input);
}

static int PVMult_set_input(PVMult *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVMult_setInput(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVMult_setInput2(PVMult *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete spectral input.");
        return NULL;
    }

    PVStream *replacement = PVStream_fromObject(arg,self->dsp.base.sr,self->dsp.base.bufsize);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_mult_prepare_input(&self->dsp,self->input_stream->core, replacement->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->input2;
    PVStream *previous_stream = self->input2_stream;
    self->input2 = Py_NewRef(arg);
    self->input2_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVMult_get_input2(PVMult *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input2);
}

static int PVMult_set_input2(PVMult *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVMult_setInput2(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVMult_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *input2;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"input", "input2", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"OO",keywords,&input, &input2))
    {
        return NULL;
    }

    PVMult *self = (PVMult *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_stream = PVStream_fromObject(input,asig_server_get_sample_rate(server),asig_server_get_buffer_size(
        server
    ));
    if (!self->input_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input = Py_NewRef(input);
    self->input2_stream = PVStream_fromObject(input2,asig_server_get_sample_rate(server),asig_server_get_buffer_size(
        server
    ));
    if (!self->input2_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input2 = Py_NewRef(input2);
    if (pv_error(asig_pv_mult_init_from_server(
        &self->dsp,
        server,
        self->input_stream->core,
        self->input2_stream->core,
        NULL
    )) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->pv_stream = pv_output(&self->dsp.base.pv,(PyObject *)self);
    if (!self->pv_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(PVMult_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for PVMult. */
static PyGetSetDef PVMult_getset[] = {
    {"input",(getter)PVMult_get_input,(setter)PVMult_set_input,NULL,NULL},
    {"input2",(getter)PVMult_get_input2,(setter)PVMult_set_input2,NULL,NULL},
    {NULL}
};

/* Immutable binding identities for PVMult. */
static PyMemberDef PVMult_members[] = {
    {"server",T_OBJECT_EX,offsetof(PVMult,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(PVMult,stream),READONLY,"stream."},
    {"pv_stream",T_OBJECT_EX,offsetof(PVMult,pv_stream),READONLY,"pv_stream."},
    {NULL}
};

/* Public configuration and scheduling methods for PVMult. */
static PyMethodDef PVMult_methods[] = {
    {"getServer",(PyCFunction)PVMult_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)PVMult_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)PVMult_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)PVMult_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"_getPVStream",(PyCFunction)PVMult_getPVStream,METH_NOARGS,"_getPVStream."},
    {"setInput",(PyCFunction)PVMult_setInput,METH_O,"setInput."},
    {"setInput2",(PyCFunction)PVMult_setInput2,METH_O,"setInput2."},
    {NULL}
};

/* Heap-type lifecycle and protocol for PVMult. */
static PyType_Slot PVMultType_slots[] = {
    {Py_tp_dealloc,PVMult_dealloc},
    {Py_tp_traverse,PVMult_traverse},
    {Py_tp_clear,PVMult_clear},
    {Py_tp_getset,PVMult_getset},
    {Py_tp_members,PVMult_members},
    {Py_tp_methods,PVMult_methods},
    {Py_tp_new,PVMult_new},
    {0,NULL}
};

/* Public base-object identity for PVMult. */
static PyType_Spec PVMultType_spec = {
    "_pyo.PVMult_base",sizeof(PVMult),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,PVMultType_slots
};

PyTypeObject *PyoCreatePVMultType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&PVMultType_spec,NULL);
}

/*****************/
/** PVMorph **/
/*****************/
/* Python provider ownership and concrete native PVMorph state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PVStream *pv_stream;
    PyObject *input;
    PVStream *input_stream;
    PyObject *input2;
    PVStream *input2_stream;
    AsigParameter fade;
    asig_pv_morph dsp;
    asig_status last_status;
} PVMorph;

static void PVMorph_compute(PVMorph *self)
{
    asig_status status = asig_pv_morph_prepare_input(&self->dsp, self->input_stream->core, self->input2_stream->core);
    if (status == ASIG_OK)
    {
        status = asig_pv_morph_process(&self->dsp);
    }
    else
    {
        self->dsp.base.pv.valid = 0;
    }

    pv_report(&self->last_status,status);
}

static int PVMorph_traverse(PVMorph *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->pv_stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->input2);
    Py_VISIT(self->input2_stream);
    Py_VISIT(self->fade.object);
    Py_VISIT(self->fade.stream);

    return 0;
}

static int PVMorph_clear(PVMorph *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    PVStream_detach(self->pv_stream);
    asig_pv_morph_destroy(&self->dsp);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Py_CLEAR(self->input2_stream);
    Py_CLEAR(self->input2);
    Asig_ClearParameter(&self->fade);
    Py_CLEAR(self->pv_stream);
    Py_CLEAR(self->server);

    return 0;
}

static void PVMorph_dealloc(PVMorph *self)
{
    pyo_GC_UNTRACK(self);
    PVMorph_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *PVMorph_getServer(PVMorph *self)
{
    GET_SERVER
}

static PyObject *PVMorph_getStream(PVMorph *self)
{
    GET_STREAM
}

static PyObject *PVMorph_getPVStream(PVMorph *self)
{
    return Py_NewRef(self->pv_stream);
}

static PyObject *PVMorph_play(PVMorph *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );

    return result;
}

static PyObject *PVMorph_stop(PVMorph *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream,self->dsp.base.sr,self->dsp.base.bufsize,args,kwds);
}

static PyObject *PVMorph_setInput(PVMorph *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete spectral input.");
        return NULL;
    }

    PVStream *replacement = PVStream_fromObject(arg,self->dsp.base.sr,self->dsp.base.bufsize);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_morph_prepare_input(&self->dsp,replacement->core, self->input2_stream->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->input;
    PVStream *previous_stream = self->input_stream;
    self->input = Py_NewRef(arg);
    self->input_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVMorph_get_input(PVMorph *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input);
}

static int PVMorph_set_input(PVMorph *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVMorph_setInput(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVMorph_setInput2(PVMorph *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete spectral input.");
        return NULL;
    }

    PVStream *replacement = PVStream_fromObject(arg,self->dsp.base.sr,self->dsp.base.bufsize);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_morph_prepare_input(&self->dsp,self->input_stream->core, replacement->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->input2;
    PVStream *previous_stream = self->input2_stream;
    self->input2 = Py_NewRef(arg);
    self->input2_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVMorph_get_input2(PVMorph *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input2);
}

static int PVMorph_set_input2(PVMorph *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVMorph_setInput2(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void PVMorph_apply_fade(void *object, double value, const asig_stream *source)
{
    pv_error(asig_pv_morph_set_fade(object,value,source));
}

static PyObject *PVMorph_setFade(PVMorph *self, PyObject *arg)
{
    return Asig_SetParameter(arg,&self->fade,PVMorph_apply_fade,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *PVMorph_get_fade(PVMorph *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->fade,self->dsp.fade);
}

static int PVMorph_set_fade(PVMorph *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete PV controls.");
        return -1;
    }

    PyObject *result = PVMorph_setFade(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVMorph_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *input2;
    PyObject *fade = NULL;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"input", "input2", "fade", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"OO|O",keywords,&input, &input2, &fade))
    {
        return NULL;
    }

    PVMorph *self = (PVMorph *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_stream = PVStream_fromObject(input,asig_server_get_sample_rate(server),asig_server_get_buffer_size(
        server
    ));
    if (!self->input_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input = Py_NewRef(input);
    self->input2_stream = PVStream_fromObject(input2,asig_server_get_sample_rate(server),asig_server_get_buffer_size(
        server
    ));
    if (!self->input2_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input2 = Py_NewRef(input2);
    if (pv_error(asig_pv_morph_init_from_server(
        &self->dsp,
        server,
        self->input_stream->core,
        self->input2_stream->core,
        NULL
    )) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->pv_stream = pv_output(&self->dsp.base.pv,(PyObject *)self);
    if (!self->pv_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (fade)
    {
        PyObject *result = PVMorph_setFade(self,fade);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(PVMorph_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for PVMorph. */
static PyGetSetDef PVMorph_getset[] = {
    {"input",(getter)PVMorph_get_input,(setter)PVMorph_set_input,NULL,NULL},
    {"input2",(getter)PVMorph_get_input2,(setter)PVMorph_set_input2,NULL,NULL},
    {"fade",(getter)PVMorph_get_fade,(setter)PVMorph_set_fade,NULL,NULL},
    {NULL}
};

/* Immutable binding identities for PVMorph. */
static PyMemberDef PVMorph_members[] = {
    {"server",T_OBJECT_EX,offsetof(PVMorph,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(PVMorph,stream),READONLY,"stream."},
    {"pv_stream",T_OBJECT_EX,offsetof(PVMorph,pv_stream),READONLY,"pv_stream."},
    {NULL}
};

/* Public configuration and scheduling methods for PVMorph. */
static PyMethodDef PVMorph_methods[] = {
    {"getServer",(PyCFunction)PVMorph_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)PVMorph_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)PVMorph_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)PVMorph_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"_getPVStream",(PyCFunction)PVMorph_getPVStream,METH_NOARGS,"_getPVStream."},
    {"setInput",(PyCFunction)PVMorph_setInput,METH_O,"setInput."},
    {"setInput2",(PyCFunction)PVMorph_setInput2,METH_O,"setInput2."},
    {"setFade",(PyCFunction)PVMorph_setFade,METH_O,"setFade."},
    {NULL}
};

/* Heap-type lifecycle and protocol for PVMorph. */
static PyType_Slot PVMorphType_slots[] = {
    {Py_tp_dealloc,PVMorph_dealloc},
    {Py_tp_traverse,PVMorph_traverse},
    {Py_tp_clear,PVMorph_clear},
    {Py_tp_getset,PVMorph_getset},
    {Py_tp_members,PVMorph_members},
    {Py_tp_methods,PVMorph_methods},
    {Py_tp_new,PVMorph_new},
    {0,NULL}
};

/* Public base-object identity for PVMorph. */
static PyType_Spec PVMorphType_spec = {
    "_pyo.PVMorph_base",sizeof(PVMorph),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,PVMorphType_slots
};

PyTypeObject *PyoCreatePVMorphType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&PVMorphType_spec,NULL);
}

/*****************/
/** PVFilter **/
/*****************/
/* Python provider ownership and concrete native PVFilter state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PVStream *pv_stream;
    PyObject *input;
    PVStream *input_stream;
    AsigParameter gain;
    PyObject *table;
    TableStream *table_stream;
    asig_pv_filter dsp;
    asig_status last_status;
} PVFilter;

static void PVFilter_compute(PVFilter *self)
{
    asig_status status = asig_pv_filter_prepare_input(&self->dsp, self->input_stream->core);
    if (status == ASIG_OK)
    {
        status = asig_pv_filter_process(&self->dsp);
    }
    else
    {
        self->dsp.base.pv.valid = 0;
    }

    pv_report(&self->last_status,status);
}

static int PVFilter_traverse(PVFilter *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->pv_stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->table);
    Py_VISIT(self->table_stream);
    Py_VISIT(self->gain.object);
    Py_VISIT(self->gain.stream);

    return 0;
}

static int PVFilter_clear(PVFilter *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    PVStream_detach(self->pv_stream);
    asig_pv_filter_destroy(&self->dsp);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Py_CLEAR(self->table_stream);
    Py_CLEAR(self->table);
    Asig_ClearParameter(&self->gain);
    Py_CLEAR(self->pv_stream);
    Py_CLEAR(self->server);

    return 0;
}

static void PVFilter_dealloc(PVFilter *self)
{
    pyo_GC_UNTRACK(self);
    PVFilter_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *PVFilter_getServer(PVFilter *self)
{
    GET_SERVER
}

static PyObject *PVFilter_getStream(PVFilter *self)
{
    GET_STREAM
}

static PyObject *PVFilter_getPVStream(PVFilter *self)
{
    return Py_NewRef(self->pv_stream);
}

static PyObject *PVFilter_play(PVFilter *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );

    return result;
}

static PyObject *PVFilter_stop(PVFilter *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream,self->dsp.base.sr,self->dsp.base.bufsize,args,kwds);
}

static PyObject *PVFilter_setInput(PVFilter *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete spectral input.");
        return NULL;
    }

    PVStream *replacement = PVStream_fromObject(arg,self->dsp.base.sr,self->dsp.base.bufsize);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_filter_prepare_input(&self->dsp,replacement->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->input;
    PVStream *previous_stream = self->input_stream;
    self->input = Py_NewRef(arg);
    self->input_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVFilter_get_input(PVFilter *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input);
}

static int PVFilter_set_input(PVFilter *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVFilter_setInput(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void PVFilter_apply_gain(void *object, double value, const asig_stream *source)
{
    pv_error(asig_pv_filter_set_gain(object,value,source));
}

static PyObject *PVFilter_setGain(PVFilter *self, PyObject *arg)
{
    return Asig_SetParameter(arg,&self->gain,PVFilter_apply_gain,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *PVFilter_get_gain(PVFilter *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->gain,self->dsp.gain);
}

static int PVFilter_set_gain(PVFilter *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete PV controls.");
        return -1;
    }

    PyObject *result = PVFilter_setGain(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVFilter_setTable(PVFilter *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete PV tables.");
        return NULL;
    }

    TableStream *replacement = Asig_GetTable(arg);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_filter_set_table(&self->dsp,replacement->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->table;
    TableStream *previous_stream = self->table_stream;
    self->table = Py_NewRef(arg);
    self->table_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVFilter_get_table(PVFilter *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->table);
}

static int PVFilter_set_table(PVFilter *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVFilter_setTable(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVFilter_setMode(PVFilter *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (value < INT_MIN || value > INT_MAX)
    {
        PyErr_SetString(PyExc_OverflowError,"PV mode exceeds int range.");
        return NULL;
    }

    if (pv_error(asig_pv_filter_set_mode(&self->dsp,(int)value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *PVFilter_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *table;
    PyObject *gain = NULL;
    int mode = 0;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"input", "table", "gain", "mode", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"OO|Oi",keywords,&input, &table, &gain, &mode))
    {
        return NULL;
    }

    PVFilter *self = (PVFilter *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_stream = PVStream_fromObject(input,asig_server_get_sample_rate(server),asig_server_get_buffer_size(
        server
    ));
    if (!self->input_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input = Py_NewRef(input);
    self->table_stream = Asig_GetTable(table);
    if (!self->table_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->table = Py_NewRef(table);
    if (pv_error(asig_pv_filter_init_from_server(
        &self->dsp,
        server,
        self->input_stream->core,
        self->table_stream->core,
        NULL
    )) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->pv_stream = pv_output(&self->dsp.base.pv,(PyObject *)self);
    if (!self->pv_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (gain)
    {
        PyObject *result = PVFilter_setGain(self,gain);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    asig_pv_filter_set_mode(&self->dsp,mode);
    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(PVFilter_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for PVFilter. */
static PyGetSetDef PVFilter_getset[] = {
    {"input",(getter)PVFilter_get_input,(setter)PVFilter_set_input,NULL,NULL},
    {"gain",(getter)PVFilter_get_gain,(setter)PVFilter_set_gain,NULL,NULL},
    {"table",(getter)PVFilter_get_table,(setter)PVFilter_set_table,NULL,NULL},
    {NULL}
};

/* Immutable binding identities for PVFilter. */
static PyMemberDef PVFilter_members[] = {
    {"server",T_OBJECT_EX,offsetof(PVFilter,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(PVFilter,stream),READONLY,"stream."},
    {"pv_stream",T_OBJECT_EX,offsetof(PVFilter,pv_stream),READONLY,"pv_stream."},
    {NULL}
};

/* Public configuration and scheduling methods for PVFilter. */
static PyMethodDef PVFilter_methods[] = {
    {"getServer",(PyCFunction)PVFilter_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)PVFilter_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)PVFilter_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)PVFilter_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"_getPVStream",(PyCFunction)PVFilter_getPVStream,METH_NOARGS,"_getPVStream."},
    {"setInput",(PyCFunction)PVFilter_setInput,METH_O,"setInput."},
    {"setGain",(PyCFunction)PVFilter_setGain,METH_O,"setGain."},
    {"setTable",(PyCFunction)PVFilter_setTable,METH_O,"setTable."},
    {"setMode",(PyCFunction)PVFilter_setMode,METH_O,"setMode."},
    {NULL}
};

/* Heap-type lifecycle and protocol for PVFilter. */
static PyType_Slot PVFilterType_slots[] = {
    {Py_tp_dealloc,PVFilter_dealloc},
    {Py_tp_traverse,PVFilter_traverse},
    {Py_tp_clear,PVFilter_clear},
    {Py_tp_getset,PVFilter_getset},
    {Py_tp_members,PVFilter_members},
    {Py_tp_methods,PVFilter_methods},
    {Py_tp_new,PVFilter_new},
    {0,NULL}
};

/* Public base-object identity for PVFilter. */
static PyType_Spec PVFilterType_spec = {
    "_pyo.PVFilter_base",sizeof(PVFilter),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,PVFilterType_slots
};

PyTypeObject *PyoCreatePVFilterType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&PVFilterType_spec,NULL);
}

/*****************/
/** PVDelay **/
/*****************/
/* Python provider ownership and concrete native PVDelay state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PVStream *pv_stream;
    PyObject *input;
    PVStream *input_stream;
    PyObject *deltable;
    TableStream *deltable_stream;
    PyObject *feedtable;
    TableStream *feedtable_stream;
    asig_pv_delay dsp;
    asig_status last_status;
} PVDelay;

static void PVDelay_compute(PVDelay *self)
{
    asig_status status = asig_pv_delay_prepare_input(&self->dsp, self->input_stream->core);
    if (status == ASIG_OK)
    {
        status = asig_pv_delay_process(&self->dsp);
    }
    else
    {
        self->dsp.base.pv.valid = 0;
    }

    pv_report(&self->last_status,status);
}

static int PVDelay_traverse(PVDelay *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->pv_stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->deltable);
    Py_VISIT(self->deltable_stream);
    Py_VISIT(self->feedtable);
    Py_VISIT(self->feedtable_stream);

    return 0;
}

static int PVDelay_clear(PVDelay *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    PVStream_detach(self->pv_stream);
    asig_pv_delay_destroy(&self->dsp);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Py_CLEAR(self->deltable_stream);
    Py_CLEAR(self->deltable);
    Py_CLEAR(self->feedtable_stream);
    Py_CLEAR(self->feedtable);
    Py_CLEAR(self->pv_stream);
    Py_CLEAR(self->server);

    return 0;
}

static void PVDelay_dealloc(PVDelay *self)
{
    pyo_GC_UNTRACK(self);
    PVDelay_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *PVDelay_getServer(PVDelay *self)
{
    GET_SERVER
}

static PyObject *PVDelay_getStream(PVDelay *self)
{
    GET_STREAM
}

static PyObject *PVDelay_getPVStream(PVDelay *self)
{
    return Py_NewRef(self->pv_stream);
}

static PyObject *PVDelay_play(PVDelay *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );

    return result;
}

static PyObject *PVDelay_stop(PVDelay *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream,self->dsp.base.sr,self->dsp.base.bufsize,args,kwds);
}

static PyObject *PVDelay_setInput(PVDelay *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete spectral input.");
        return NULL;
    }

    PVStream *replacement = PVStream_fromObject(arg,self->dsp.base.sr,self->dsp.base.bufsize);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_delay_prepare_input(&self->dsp,replacement->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->input;
    PVStream *previous_stream = self->input_stream;
    self->input = Py_NewRef(arg);
    self->input_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVDelay_get_input(PVDelay *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input);
}

static int PVDelay_set_input(PVDelay *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVDelay_setInput(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVDelay_setDeltable(PVDelay *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete PV tables.");
        return NULL;
    }

    TableStream *replacement = Asig_GetTable(arg);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_delay_set_deltable(&self->dsp,replacement->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->deltable;
    TableStream *previous_stream = self->deltable_stream;
    self->deltable = Py_NewRef(arg);
    self->deltable_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVDelay_get_deltable(PVDelay *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->deltable);
}

static int PVDelay_set_deltable(PVDelay *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVDelay_setDeltable(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVDelay_setFeedtable(PVDelay *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete PV tables.");
        return NULL;
    }

    TableStream *replacement = Asig_GetTable(arg);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_delay_set_feedtable(&self->dsp,replacement->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->feedtable;
    TableStream *previous_stream = self->feedtable_stream;
    self->feedtable = Py_NewRef(arg);
    self->feedtable_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVDelay_get_feedtable(PVDelay *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->feedtable);
}

static int PVDelay_set_feedtable(PVDelay *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVDelay_setFeedtable(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVDelay_setMode(PVDelay *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (value < INT_MIN || value > INT_MAX)
    {
        PyErr_SetString(PyExc_OverflowError,"PV mode exceeds int range.");
        return NULL;
    }

    if (pv_error(asig_pv_delay_set_mode(&self->dsp,(int)value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *PVDelay_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *deltable;
    PyObject *feedtable;
    double maxdelay = 1;
    int mode = 0;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"input", "deltable", "feedtable", "maxdelay", "mode", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"OOO|di",keywords,&input, &deltable, &feedtable, &maxdelay, &mode))
    {
        return NULL;
    }

    PVDelay *self = (PVDelay *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_stream = PVStream_fromObject(input,asig_server_get_sample_rate(server),asig_server_get_buffer_size(
        server
    ));
    if (!self->input_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input = Py_NewRef(input);
    self->deltable_stream = Asig_GetTable(deltable);
    if (!self->deltable_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->deltable = Py_NewRef(deltable);
    self->feedtable_stream = Asig_GetTable(feedtable);
    if (!self->feedtable_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->feedtable = Py_NewRef(feedtable);
    if (pv_error(asig_pv_delay_init_from_server(
        &self->dsp,
        server,
        self->input_stream->core,
        self->deltable_stream->core,
        self->feedtable_stream->core,
        maxdelay,
        NULL
    )) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->pv_stream = pv_output(&self->dsp.base.pv,(PyObject *)self);
    if (!self->pv_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_pv_delay_set_mode(&self->dsp,mode);
    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(PVDelay_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for PVDelay. */
static PyGetSetDef PVDelay_getset[] = {
    {"input",(getter)PVDelay_get_input,(setter)PVDelay_set_input,NULL,NULL},
    {"deltable",(getter)PVDelay_get_deltable,(setter)PVDelay_set_deltable,NULL,NULL},
    {"feedtable",(getter)PVDelay_get_feedtable,(setter)PVDelay_set_feedtable,NULL,NULL},
    {NULL}
};

/* Immutable binding identities for PVDelay. */
static PyMemberDef PVDelay_members[] = {
    {"server",T_OBJECT_EX,offsetof(PVDelay,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(PVDelay,stream),READONLY,"stream."},
    {"pv_stream",T_OBJECT_EX,offsetof(PVDelay,pv_stream),READONLY,"pv_stream."},
    {NULL}
};

/* Public configuration and scheduling methods for PVDelay. */
static PyMethodDef PVDelay_methods[] = {
    {"getServer",(PyCFunction)PVDelay_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)PVDelay_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)PVDelay_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)PVDelay_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"_getPVStream",(PyCFunction)PVDelay_getPVStream,METH_NOARGS,"_getPVStream."},
    {"setInput",(PyCFunction)PVDelay_setInput,METH_O,"setInput."},
    {"setDeltable",(PyCFunction)PVDelay_setDeltable,METH_O,"setDeltable."},
    {"setFeedtable",(PyCFunction)PVDelay_setFeedtable,METH_O,"setFeedtable."},
    {"setMode",(PyCFunction)PVDelay_setMode,METH_O,"setMode."},
    {NULL}
};

/* Heap-type lifecycle and protocol for PVDelay. */
static PyType_Slot PVDelayType_slots[] = {
    {Py_tp_dealloc,PVDelay_dealloc},
    {Py_tp_traverse,PVDelay_traverse},
    {Py_tp_clear,PVDelay_clear},
    {Py_tp_getset,PVDelay_getset},
    {Py_tp_members,PVDelay_members},
    {Py_tp_methods,PVDelay_methods},
    {Py_tp_new,PVDelay_new},
    {0,NULL}
};

/* Public base-object identity for PVDelay. */
static PyType_Spec PVDelayType_spec = {
    "_pyo.PVDelay_base",sizeof(PVDelay),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,PVDelayType_slots
};

PyTypeObject *PyoCreatePVDelayType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&PVDelayType_spec,NULL);
}

/*****************/
/** PVBuffer **/
/*****************/
/* Python provider ownership and concrete native PVBuffer state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PVStream *pv_stream;
    PyObject *input;
    PVStream *input_stream;
    AsigParameter pitch;
    AsigParameter index;
    asig_pv_buffer dsp;
    asig_status last_status;
} PVBuffer;

static void PVBuffer_compute(PVBuffer *self)
{
    asig_status status = asig_pv_buffer_prepare_input(&self->dsp, self->input_stream->core);
    if (status == ASIG_OK)
    {
        status = asig_pv_buffer_process(&self->dsp);
    }
    else
    {
        self->dsp.base.pv.valid = 0;
    }

    pv_report(&self->last_status,status);
}

static int PVBuffer_traverse(PVBuffer *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->pv_stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->pitch.object);
    Py_VISIT(self->pitch.stream);
    Py_VISIT(self->index.object);
    Py_VISIT(self->index.stream);

    return 0;
}

static int PVBuffer_clear(PVBuffer *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    PVStream_detach(self->pv_stream);
    asig_pv_buffer_destroy(&self->dsp);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->pitch);
    Asig_ClearParameter(&self->index);
    Py_CLEAR(self->pv_stream);
    Py_CLEAR(self->server);

    return 0;
}

static void PVBuffer_dealloc(PVBuffer *self)
{
    pyo_GC_UNTRACK(self);
    PVBuffer_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *PVBuffer_getServer(PVBuffer *self)
{
    GET_SERVER
}

static PyObject *PVBuffer_getStream(PVBuffer *self)
{
    GET_STREAM
}

static PyObject *PVBuffer_getPVStream(PVBuffer *self)
{
    return Py_NewRef(self->pv_stream);
}

static PyObject *PVBuffer_play(PVBuffer *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );
    if (result)
    {
        asig_pv_buffer_rewind(&self->dsp);
    }

    return result;
}

static PyObject *PVBuffer_stop(PVBuffer *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream,self->dsp.base.sr,self->dsp.base.bufsize,args,kwds);
}

static PyObject *PVBuffer_setInput(PVBuffer *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete spectral input.");
        return NULL;
    }

    PVStream *replacement = PVStream_fromObject(arg,self->dsp.base.sr,self->dsp.base.bufsize);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_buffer_prepare_input(&self->dsp,replacement->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->input;
    PVStream *previous_stream = self->input_stream;
    self->input = Py_NewRef(arg);
    self->input_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVBuffer_get_input(PVBuffer *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input);
}

static int PVBuffer_set_input(PVBuffer *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVBuffer_setInput(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void PVBuffer_apply_pitch(void *object, double value, const asig_stream *source)
{
    pv_error(asig_pv_buffer_set_pitch(object,value,source));
}

static PyObject *PVBuffer_setPitch(PVBuffer *self, PyObject *arg)
{
    return Asig_SetParameter(arg,&self->pitch,PVBuffer_apply_pitch,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *PVBuffer_get_pitch(PVBuffer *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->pitch,self->dsp.pitch);
}

static int PVBuffer_set_pitch(PVBuffer *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete PV controls.");
        return -1;
    }

    PyObject *result = PVBuffer_setPitch(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVBuffer_setIndex(PVBuffer *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete buffer index.");
        return NULL;
    }

    Stream *stream = Asig_GetStream(arg,self->dsp.base.bufsize);
    if (!stream)
    {
        return NULL;
    }

    if (pv_error(asig_pv_buffer_set_index(&self->dsp,stream->core)) < 0)
    {
        Py_DECREF(stream);
        return NULL;
    }

    AsigParameter previous = self->index;
    self->index.object = Py_NewRef(arg);self->index.stream = stream;
    Asig_ClearParameter(&previous);
    Py_RETURN_NONE;
}

static PyObject *PVBuffer_get_index(PVBuffer *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->index.object);
}

static int PVBuffer_set_index(PVBuffer *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVBuffer_setIndex(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVBuffer_setLength(PVBuffer *self, PyObject *arg)
{
    double length = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || pv_error(asig_pv_buffer_set_length(&self->dsp,length)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *PVBuffer_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *index;
    PyObject *pitch = NULL;
    double length = 1;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"input", "index", "pitch", "length", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"OO|Od",keywords,&input, &index, &pitch, &length))
    {
        return NULL;
    }

    PVBuffer *self = (PVBuffer *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_stream = PVStream_fromObject(input,asig_server_get_sample_rate(server),asig_server_get_buffer_size(
        server
    ));
    if (!self->input_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input = Py_NewRef(input);
    self->index.stream = Asig_GetStream(index,asig_server_get_buffer_size(server));
    if (!self->index.stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->index.object = Py_NewRef(index);
    if (pv_error(asig_pv_buffer_init_from_server(
        &self->dsp,
        server,
        self->input_stream->core,
        self->index.stream->core,
        length,
        NULL
    )) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->pv_stream = pv_output(&self->dsp.base.pv,(PyObject *)self);
    if (!self->pv_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (pitch)
    {
        PyObject *result = PVBuffer_setPitch(self,pitch);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(PVBuffer_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for PVBuffer. */
static PyGetSetDef PVBuffer_getset[] = {
    {"input",(getter)PVBuffer_get_input,(setter)PVBuffer_set_input,NULL,NULL},
    {"pitch",(getter)PVBuffer_get_pitch,(setter)PVBuffer_set_pitch,NULL,NULL},
    {"index",(getter)PVBuffer_get_index,(setter)PVBuffer_set_index,NULL,NULL},
    {NULL}
};

/* Immutable binding identities for PVBuffer. */
static PyMemberDef PVBuffer_members[] = {
    {"server",T_OBJECT_EX,offsetof(PVBuffer,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(PVBuffer,stream),READONLY,"stream."},
    {"pv_stream",T_OBJECT_EX,offsetof(PVBuffer,pv_stream),READONLY,"pv_stream."},
    {NULL}
};

/* Public configuration and scheduling methods for PVBuffer. */
static PyMethodDef PVBuffer_methods[] = {
    {"getServer",(PyCFunction)PVBuffer_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)PVBuffer_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)PVBuffer_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)PVBuffer_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"_getPVStream",(PyCFunction)PVBuffer_getPVStream,METH_NOARGS,"_getPVStream."},
    {"setInput",(PyCFunction)PVBuffer_setInput,METH_O,"setInput."},
    {"setPitch",(PyCFunction)PVBuffer_setPitch,METH_O,"setPitch."},
    {"setIndex",(PyCFunction)PVBuffer_setIndex,METH_O,"setIndex."},
    {"setLength",(PyCFunction)PVBuffer_setLength,METH_O,"setLength."},
    {NULL}
};

/* Heap-type lifecycle and protocol for PVBuffer. */
static PyType_Slot PVBufferType_slots[] = {
    {Py_tp_dealloc,PVBuffer_dealloc},
    {Py_tp_traverse,PVBuffer_traverse},
    {Py_tp_clear,PVBuffer_clear},
    {Py_tp_getset,PVBuffer_getset},
    {Py_tp_members,PVBuffer_members},
    {Py_tp_methods,PVBuffer_methods},
    {Py_tp_new,PVBuffer_new},
    {0,NULL}
};

/* Public base-object identity for PVBuffer. */
static PyType_Spec PVBufferType_spec = {
    "_pyo.PVBuffer_base",sizeof(PVBuffer),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,PVBufferType_slots
};

PyTypeObject *PyoCreatePVBufferType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&PVBufferType_spec,NULL);
}

/*****************/
/** PVShift **/
/*****************/
/* Python provider ownership and concrete native PVShift state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PVStream *pv_stream;
    PyObject *input;
    PVStream *input_stream;
    AsigParameter shift;
    asig_pv_shift dsp;
    asig_status last_status;
} PVShift;

static void PVShift_compute(PVShift *self)
{
    asig_status status = asig_pv_shift_prepare_input(&self->dsp, self->input_stream->core);
    if (status == ASIG_OK)
    {
        status = asig_pv_shift_process(&self->dsp);
    }
    else
    {
        self->dsp.base.pv.valid = 0;
    }

    pv_report(&self->last_status,status);
}

static int PVShift_traverse(PVShift *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->pv_stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->shift.object);
    Py_VISIT(self->shift.stream);

    return 0;
}

static int PVShift_clear(PVShift *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    PVStream_detach(self->pv_stream);
    asig_pv_shift_destroy(&self->dsp);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->shift);
    Py_CLEAR(self->pv_stream);
    Py_CLEAR(self->server);

    return 0;
}

static void PVShift_dealloc(PVShift *self)
{
    pyo_GC_UNTRACK(self);
    PVShift_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *PVShift_getServer(PVShift *self)
{
    GET_SERVER
}

static PyObject *PVShift_getStream(PVShift *self)
{
    GET_STREAM
}

static PyObject *PVShift_getPVStream(PVShift *self)
{
    return Py_NewRef(self->pv_stream);
}

static PyObject *PVShift_play(PVShift *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );

    return result;
}

static PyObject *PVShift_stop(PVShift *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream,self->dsp.base.sr,self->dsp.base.bufsize,args,kwds);
}

static PyObject *PVShift_setInput(PVShift *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete spectral input.");
        return NULL;
    }

    PVStream *replacement = PVStream_fromObject(arg,self->dsp.base.sr,self->dsp.base.bufsize);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_shift_prepare_input(&self->dsp,replacement->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->input;
    PVStream *previous_stream = self->input_stream;
    self->input = Py_NewRef(arg);
    self->input_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVShift_get_input(PVShift *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input);
}

static int PVShift_set_input(PVShift *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVShift_setInput(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void PVShift_apply_shift(void *object, double value, const asig_stream *source)
{
    pv_error(asig_pv_shift_set_shift(object,value,source));
}

static PyObject *PVShift_setShift(PVShift *self, PyObject *arg)
{
    return Asig_SetParameter(arg,&self->shift,PVShift_apply_shift,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *PVShift_get_shift(PVShift *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->shift,self->dsp.shift);
}

static int PVShift_set_shift(PVShift *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete PV controls.");
        return -1;
    }

    PyObject *result = PVShift_setShift(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVShift_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *shift = NULL;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"input", "shift", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"O|O",keywords,&input, &shift))
    {
        return NULL;
    }

    PVShift *self = (PVShift *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_stream = PVStream_fromObject(input,asig_server_get_sample_rate(server),asig_server_get_buffer_size(
        server
    ));
    if (!self->input_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input = Py_NewRef(input);
    if (pv_error(asig_pv_shift_init_from_server(&self->dsp,server,self->input_stream->core, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->pv_stream = pv_output(&self->dsp.base.pv,(PyObject *)self);
    if (!self->pv_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (shift)
    {
        PyObject *result = PVShift_setShift(self,shift);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(PVShift_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for PVShift. */
static PyGetSetDef PVShift_getset[] = {
    {"input",(getter)PVShift_get_input,(setter)PVShift_set_input,NULL,NULL},
    {"shift",(getter)PVShift_get_shift,(setter)PVShift_set_shift,NULL,NULL},
    {NULL}
};

/* Immutable binding identities for PVShift. */
static PyMemberDef PVShift_members[] = {
    {"server",T_OBJECT_EX,offsetof(PVShift,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(PVShift,stream),READONLY,"stream."},
    {"pv_stream",T_OBJECT_EX,offsetof(PVShift,pv_stream),READONLY,"pv_stream."},
    {NULL}
};

/* Public configuration and scheduling methods for PVShift. */
static PyMethodDef PVShift_methods[] = {
    {"getServer",(PyCFunction)PVShift_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)PVShift_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)PVShift_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)PVShift_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"_getPVStream",(PyCFunction)PVShift_getPVStream,METH_NOARGS,"_getPVStream."},
    {"setInput",(PyCFunction)PVShift_setInput,METH_O,"setInput."},
    {"setShift",(PyCFunction)PVShift_setShift,METH_O,"setShift."},
    {NULL}
};

/* Heap-type lifecycle and protocol for PVShift. */
static PyType_Slot PVShiftType_slots[] = {
    {Py_tp_dealloc,PVShift_dealloc},
    {Py_tp_traverse,PVShift_traverse},
    {Py_tp_clear,PVShift_clear},
    {Py_tp_getset,PVShift_getset},
    {Py_tp_members,PVShift_members},
    {Py_tp_methods,PVShift_methods},
    {Py_tp_new,PVShift_new},
    {0,NULL}
};

/* Public base-object identity for PVShift. */
static PyType_Spec PVShiftType_spec = {
    "_pyo.PVShift_base",sizeof(PVShift),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,PVShiftType_slots
};

PyTypeObject *PyoCreatePVShiftType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&PVShiftType_spec,NULL);
}

/*****************/
/** PVAmpMod **/
/*****************/
/* Python provider ownership and concrete native PVAmpMod state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PVStream *pv_stream;
    PyObject *input;
    PVStream *input_stream;
    AsigParameter basefreq;
    AsigParameter spread;
    asig_pv_amp_mod dsp;
    asig_status last_status;
} PVAmpMod;

static void PVAmpMod_compute(PVAmpMod *self)
{
    asig_status status = asig_pv_amp_mod_prepare_input(&self->dsp, self->input_stream->core);
    if (status == ASIG_OK)
    {
        status = asig_pv_amp_mod_process(&self->dsp);
    }
    else
    {
        self->dsp.base.pv.valid = 0;
    }

    pv_report(&self->last_status,status);
}

static int PVAmpMod_traverse(PVAmpMod *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->pv_stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->basefreq.object);
    Py_VISIT(self->basefreq.stream);
    Py_VISIT(self->spread.object);
    Py_VISIT(self->spread.stream);

    return 0;
}

static int PVAmpMod_clear(PVAmpMod *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    PVStream_detach(self->pv_stream);
    asig_pv_amp_mod_destroy(&self->dsp);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->basefreq);
    Asig_ClearParameter(&self->spread);
    Py_CLEAR(self->pv_stream);
    Py_CLEAR(self->server);

    return 0;
}

static void PVAmpMod_dealloc(PVAmpMod *self)
{
    pyo_GC_UNTRACK(self);
    PVAmpMod_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *PVAmpMod_getServer(PVAmpMod *self)
{
    GET_SERVER
}

static PyObject *PVAmpMod_getStream(PVAmpMod *self)
{
    GET_STREAM
}

static PyObject *PVAmpMod_getPVStream(PVAmpMod *self)
{
    return Py_NewRef(self->pv_stream);
}

static PyObject *PVAmpMod_play(PVAmpMod *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );

    return result;
}

static PyObject *PVAmpMod_stop(PVAmpMod *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream,self->dsp.base.sr,self->dsp.base.bufsize,args,kwds);
}

static PyObject *PVAmpMod_setInput(PVAmpMod *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete spectral input.");
        return NULL;
    }

    PVStream *replacement = PVStream_fromObject(arg,self->dsp.base.sr,self->dsp.base.bufsize);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_amp_mod_prepare_input(&self->dsp,replacement->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->input;
    PVStream *previous_stream = self->input_stream;
    self->input = Py_NewRef(arg);
    self->input_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVAmpMod_get_input(PVAmpMod *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input);
}

static int PVAmpMod_set_input(PVAmpMod *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVAmpMod_setInput(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void PVAmpMod_apply_basefreq(void *object, double value, const asig_stream *source)
{
    pv_error(asig_pv_amp_mod_set_basefreq(object,value,source));
}

static PyObject *PVAmpMod_setBasefreq(PVAmpMod *self, PyObject *arg)
{
    return Asig_SetParameter(arg,&self->basefreq,PVAmpMod_apply_basefreq,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *PVAmpMod_get_basefreq(PVAmpMod *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->basefreq,self->dsp.basefreq);
}

static int PVAmpMod_set_basefreq(PVAmpMod *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete PV controls.");
        return -1;
    }

    PyObject *result = PVAmpMod_setBasefreq(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void PVAmpMod_apply_spread(void *object, double value, const asig_stream *source)
{
    pv_error(asig_pv_amp_mod_set_spread(object,value,source));
}

static PyObject *PVAmpMod_setSpread(PVAmpMod *self, PyObject *arg)
{
    return Asig_SetParameter(arg,&self->spread,PVAmpMod_apply_spread,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *PVAmpMod_get_spread(PVAmpMod *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->spread,self->dsp.spread);
}

static int PVAmpMod_set_spread(PVAmpMod *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete PV controls.");
        return -1;
    }

    PyObject *result = PVAmpMod_setSpread(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVAmpMod_setShape(PVAmpMod *self, PyObject *arg)
{
    long shape = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    asig_pv_amp_mod_set_shape(&self->dsp,shape < 0 || shape > 7 ? 0 : (int)shape);
    Py_RETURN_NONE;
}

static PyObject *PVAmpMod_reset(PVAmpMod *self, PyObject *ignored)
{
    (void)ignored;
    asig_pv_amp_mod_reset(&self->dsp);
    Py_RETURN_NONE;
}

static PyObject *PVAmpMod_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *basefreq = NULL;
    PyObject *spread = NULL;
    int shape = 0;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"input", "basefreq", "spread", "shape", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"O|OOi",keywords,&input, &basefreq, &spread, &shape))
    {
        return NULL;
    }

    PVAmpMod *self = (PVAmpMod *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_stream = PVStream_fromObject(input,asig_server_get_sample_rate(server),asig_server_get_buffer_size(
        server
    ));
    if (!self->input_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input = Py_NewRef(input);
    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (pv_error(asig_pv_amp_mod_init_from_server(
        &self->dsp,
        server,
        self->input_stream->core,
        shape,
        &state->rand_seed,
        NULL
    )) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->pv_stream = pv_output(&self->dsp.base.pv,(PyObject *)self);
    if (!self->pv_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (basefreq)
    {
        PyObject *result = PVAmpMod_setBasefreq(self,basefreq);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (spread)
    {
        PyObject *result = PVAmpMod_setSpread(self,spread);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(PVAmpMod_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for PVAmpMod. */
static PyGetSetDef PVAmpMod_getset[] = {
    {"input",(getter)PVAmpMod_get_input,(setter)PVAmpMod_set_input,NULL,NULL},
    {"basefreq",(getter)PVAmpMod_get_basefreq,(setter)PVAmpMod_set_basefreq,NULL,NULL},
    {"spread",(getter)PVAmpMod_get_spread,(setter)PVAmpMod_set_spread,NULL,NULL},
    {NULL}
};

/* Immutable binding identities for PVAmpMod. */
static PyMemberDef PVAmpMod_members[] = {
    {"server",T_OBJECT_EX,offsetof(PVAmpMod,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(PVAmpMod,stream),READONLY,"stream."},
    {"pv_stream",T_OBJECT_EX,offsetof(PVAmpMod,pv_stream),READONLY,"pv_stream."},
    {NULL}
};

/* Public configuration and scheduling methods for PVAmpMod. */
static PyMethodDef PVAmpMod_methods[] = {
    {"getServer",(PyCFunction)PVAmpMod_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)PVAmpMod_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)PVAmpMod_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)PVAmpMod_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"_getPVStream",(PyCFunction)PVAmpMod_getPVStream,METH_NOARGS,"_getPVStream."},
    {"setInput",(PyCFunction)PVAmpMod_setInput,METH_O,"setInput."},
    {"setBasefreq",(PyCFunction)PVAmpMod_setBasefreq,METH_O,"setBasefreq."},
    {"setSpread",(PyCFunction)PVAmpMod_setSpread,METH_O,"setSpread."},
    {"setShape",(PyCFunction)PVAmpMod_setShape,METH_O,"setShape."},
    {"reset",(PyCFunction)PVAmpMod_reset,METH_NOARGS,"reset."},
    {NULL}
};

/* Heap-type lifecycle and protocol for PVAmpMod. */
static PyType_Slot PVAmpModType_slots[] = {
    {Py_tp_dealloc,PVAmpMod_dealloc},
    {Py_tp_traverse,PVAmpMod_traverse},
    {Py_tp_clear,PVAmpMod_clear},
    {Py_tp_getset,PVAmpMod_getset},
    {Py_tp_members,PVAmpMod_members},
    {Py_tp_methods,PVAmpMod_methods},
    {Py_tp_new,PVAmpMod_new},
    {0,NULL}
};

/* Public base-object identity for PVAmpMod. */
static PyType_Spec PVAmpModType_spec = {
    "_pyo.PVAmpMod_base",sizeof(PVAmpMod),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,PVAmpModType_slots
};

PyTypeObject *PyoCreatePVAmpModType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&PVAmpModType_spec,NULL);
}

/*****************/
/** PVFreqMod **/
/*****************/
/* Python provider ownership and concrete native PVFreqMod state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PVStream *pv_stream;
    PyObject *input;
    PVStream *input_stream;
    AsigParameter basefreq;
    AsigParameter spread;
    AsigParameter depth;
    asig_pv_freq_mod dsp;
    asig_status last_status;
} PVFreqMod;

static void PVFreqMod_compute(PVFreqMod *self)
{
    asig_status status = asig_pv_freq_mod_prepare_input(&self->dsp, self->input_stream->core);
    if (status == ASIG_OK)
    {
        status = asig_pv_freq_mod_process(&self->dsp);
    }
    else
    {
        self->dsp.base.pv.valid = 0;
    }

    pv_report(&self->last_status,status);
}

static int PVFreqMod_traverse(PVFreqMod *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->pv_stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->basefreq.object);
    Py_VISIT(self->basefreq.stream);
    Py_VISIT(self->spread.object);
    Py_VISIT(self->spread.stream);
    Py_VISIT(self->depth.object);
    Py_VISIT(self->depth.stream);

    return 0;
}

static int PVFreqMod_clear(PVFreqMod *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    PVStream_detach(self->pv_stream);
    asig_pv_freq_mod_destroy(&self->dsp);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->basefreq);
    Asig_ClearParameter(&self->spread);
    Asig_ClearParameter(&self->depth);
    Py_CLEAR(self->pv_stream);
    Py_CLEAR(self->server);

    return 0;
}

static void PVFreqMod_dealloc(PVFreqMod *self)
{
    pyo_GC_UNTRACK(self);
    PVFreqMod_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *PVFreqMod_getServer(PVFreqMod *self)
{
    GET_SERVER
}

static PyObject *PVFreqMod_getStream(PVFreqMod *self)
{
    GET_STREAM
}

static PyObject *PVFreqMod_getPVStream(PVFreqMod *self)
{
    return Py_NewRef(self->pv_stream);
}

static PyObject *PVFreqMod_play(PVFreqMod *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );

    return result;
}

static PyObject *PVFreqMod_stop(PVFreqMod *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream,self->dsp.base.sr,self->dsp.base.bufsize,args,kwds);
}

static PyObject *PVFreqMod_setInput(PVFreqMod *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete spectral input.");
        return NULL;
    }

    PVStream *replacement = PVStream_fromObject(arg,self->dsp.base.sr,self->dsp.base.bufsize);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_freq_mod_prepare_input(&self->dsp,replacement->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->input;
    PVStream *previous_stream = self->input_stream;
    self->input = Py_NewRef(arg);
    self->input_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVFreqMod_get_input(PVFreqMod *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input);
}

static int PVFreqMod_set_input(PVFreqMod *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVFreqMod_setInput(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void PVFreqMod_apply_basefreq(void *object, double value, const asig_stream *source)
{
    pv_error(asig_pv_freq_mod_set_basefreq(object,value,source));
}

static PyObject *PVFreqMod_setBasefreq(PVFreqMod *self, PyObject *arg)
{
    return Asig_SetParameter(arg,&self->basefreq,PVFreqMod_apply_basefreq,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *PVFreqMod_get_basefreq(PVFreqMod *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->basefreq,self->dsp.basefreq);
}

static int PVFreqMod_set_basefreq(PVFreqMod *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete PV controls.");
        return -1;
    }

    PyObject *result = PVFreqMod_setBasefreq(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void PVFreqMod_apply_spread(void *object, double value, const asig_stream *source)
{
    pv_error(asig_pv_freq_mod_set_spread(object,value,source));
}

static PyObject *PVFreqMod_setSpread(PVFreqMod *self, PyObject *arg)
{
    return Asig_SetParameter(arg,&self->spread,PVFreqMod_apply_spread,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *PVFreqMod_get_spread(PVFreqMod *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->spread,self->dsp.spread);
}

static int PVFreqMod_set_spread(PVFreqMod *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete PV controls.");
        return -1;
    }

    PyObject *result = PVFreqMod_setSpread(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void PVFreqMod_apply_depth(void *object, double value, const asig_stream *source)
{
    pv_error(asig_pv_freq_mod_set_depth(object,value,source));
}

static PyObject *PVFreqMod_setDepth(PVFreqMod *self, PyObject *arg)
{
    return Asig_SetParameter(arg,&self->depth,PVFreqMod_apply_depth,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *PVFreqMod_get_depth(PVFreqMod *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->depth,self->dsp.depth);
}

static int PVFreqMod_set_depth(PVFreqMod *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete PV controls.");
        return -1;
    }

    PyObject *result = PVFreqMod_setDepth(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVFreqMod_setShape(PVFreqMod *self, PyObject *arg)
{
    long shape = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    asig_pv_freq_mod_set_shape(&self->dsp,shape < 0 || shape > 7 ? 0 : (int)shape);
    Py_RETURN_NONE;
}

static PyObject *PVFreqMod_reset(PVFreqMod *self, PyObject *ignored)
{
    (void)ignored;
    asig_pv_freq_mod_reset(&self->dsp);
    Py_RETURN_NONE;
}

static PyObject *PVFreqMod_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *basefreq = NULL;
    PyObject *spread = NULL;
    PyObject *depth = NULL;
    int shape = 0;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"input", "basefreq", "spread", "depth", "shape", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"O|OOOi",keywords,&input, &basefreq, &spread, &depth, &shape))
    {
        return NULL;
    }

    PVFreqMod *self = (PVFreqMod *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_stream = PVStream_fromObject(input,asig_server_get_sample_rate(server),asig_server_get_buffer_size(
        server
    ));
    if (!self->input_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input = Py_NewRef(input);
    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (pv_error(asig_pv_freq_mod_init_from_server(
        &self->dsp,
        server,
        self->input_stream->core,
        shape,
        &state->rand_seed,
        NULL
    )) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->pv_stream = pv_output(&self->dsp.base.pv,(PyObject *)self);
    if (!self->pv_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (basefreq)
    {
        PyObject *result = PVFreqMod_setBasefreq(self,basefreq);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (spread)
    {
        PyObject *result = PVFreqMod_setSpread(self,spread);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (depth)
    {
        PyObject *result = PVFreqMod_setDepth(self,depth);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(PVFreqMod_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for PVFreqMod. */
static PyGetSetDef PVFreqMod_getset[] = {
    {"input",(getter)PVFreqMod_get_input,(setter)PVFreqMod_set_input,NULL,NULL},
    {"basefreq",(getter)PVFreqMod_get_basefreq,(setter)PVFreqMod_set_basefreq,NULL,NULL},
    {"spread",(getter)PVFreqMod_get_spread,(setter)PVFreqMod_set_spread,NULL,NULL},
    {"depth",(getter)PVFreqMod_get_depth,(setter)PVFreqMod_set_depth,NULL,NULL},
    {NULL}
};

/* Immutable binding identities for PVFreqMod. */
static PyMemberDef PVFreqMod_members[] = {
    {"server",T_OBJECT_EX,offsetof(PVFreqMod,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(PVFreqMod,stream),READONLY,"stream."},
    {"pv_stream",T_OBJECT_EX,offsetof(PVFreqMod,pv_stream),READONLY,"pv_stream."},
    {NULL}
};

/* Public configuration and scheduling methods for PVFreqMod. */
static PyMethodDef PVFreqMod_methods[] = {
    {"getServer",(PyCFunction)PVFreqMod_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)PVFreqMod_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)PVFreqMod_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)PVFreqMod_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"_getPVStream",(PyCFunction)PVFreqMod_getPVStream,METH_NOARGS,"_getPVStream."},
    {"setInput",(PyCFunction)PVFreqMod_setInput,METH_O,"setInput."},
    {"setBasefreq",(PyCFunction)PVFreqMod_setBasefreq,METH_O,"setBasefreq."},
    {"setSpread",(PyCFunction)PVFreqMod_setSpread,METH_O,"setSpread."},
    {"setDepth",(PyCFunction)PVFreqMod_setDepth,METH_O,"setDepth."},
    {"setShape",(PyCFunction)PVFreqMod_setShape,METH_O,"setShape."},
    {"reset",(PyCFunction)PVFreqMod_reset,METH_NOARGS,"reset."},
    {NULL}
};

/* Heap-type lifecycle and protocol for PVFreqMod. */
static PyType_Slot PVFreqModType_slots[] = {
    {Py_tp_dealloc,PVFreqMod_dealloc},
    {Py_tp_traverse,PVFreqMod_traverse},
    {Py_tp_clear,PVFreqMod_clear},
    {Py_tp_getset,PVFreqMod_getset},
    {Py_tp_members,PVFreqMod_members},
    {Py_tp_methods,PVFreqMod_methods},
    {Py_tp_new,PVFreqMod_new},
    {0,NULL}
};

/* Public base-object identity for PVFreqMod. */
static PyType_Spec PVFreqModType_spec = {
    "_pyo.PVFreqMod_base",sizeof(PVFreqMod),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,PVFreqModType_slots
};

PyTypeObject *PyoCreatePVFreqModType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&PVFreqModType_spec,NULL);
}

/*****************/
/** PVBufLoops **/
/*****************/
/* Python provider ownership and concrete native PVBufLoops state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PVStream *pv_stream;
    PyObject *input;
    PVStream *input_stream;
    AsigParameter low;
    AsigParameter high;
    asig_pv_buf_loops dsp;
    asig_status last_status;
} PVBufLoops;

static void PVBufLoops_compute(PVBufLoops *self)
{
    asig_status status = asig_pv_buf_loops_prepare_input(&self->dsp, self->input_stream->core);
    if (status == ASIG_OK)
    {
        status = asig_pv_buf_loops_process(&self->dsp);
    }
    else
    {
        self->dsp.base.pv.valid = 0;
    }

    pv_report(&self->last_status,status);
}

static int PVBufLoops_traverse(PVBufLoops *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->pv_stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->low.object);
    Py_VISIT(self->low.stream);
    Py_VISIT(self->high.object);
    Py_VISIT(self->high.stream);

    return 0;
}

static int PVBufLoops_clear(PVBufLoops *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    PVStream_detach(self->pv_stream);
    asig_pv_buf_loops_destroy(&self->dsp);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->low);
    Asig_ClearParameter(&self->high);
    Py_CLEAR(self->pv_stream);
    Py_CLEAR(self->server);

    return 0;
}

static void PVBufLoops_dealloc(PVBufLoops *self)
{
    pyo_GC_UNTRACK(self);
    PVBufLoops_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *PVBufLoops_getServer(PVBufLoops *self)
{
    GET_SERVER
}

static PyObject *PVBufLoops_getStream(PVBufLoops *self)
{
    GET_STREAM
}

static PyObject *PVBufLoops_getPVStream(PVBufLoops *self)
{
    return Py_NewRef(self->pv_stream);
}

static PyObject *PVBufLoops_play(PVBufLoops *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );
    if (result)
    {
        asig_pv_buf_loops_rewind(&self->dsp);
    }

    return result;
}

static PyObject *PVBufLoops_stop(PVBufLoops *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream,self->dsp.base.sr,self->dsp.base.bufsize,args,kwds);
}

static PyObject *PVBufLoops_setInput(PVBufLoops *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete spectral input.");
        return NULL;
    }

    PVStream *replacement = PVStream_fromObject(arg,self->dsp.base.sr,self->dsp.base.bufsize);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_buf_loops_prepare_input(&self->dsp,replacement->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->input;
    PVStream *previous_stream = self->input_stream;
    self->input = Py_NewRef(arg);
    self->input_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVBufLoops_get_input(PVBufLoops *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input);
}

static int PVBufLoops_set_input(PVBufLoops *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVBufLoops_setInput(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void PVBufLoops_apply_low(void *object, double value, const asig_stream *source)
{
    pv_error(asig_pv_buf_loops_set_low(object,value,source));
}

static PyObject *PVBufLoops_setLow(PVBufLoops *self, PyObject *arg)
{
    return Asig_SetParameter(arg,&self->low,PVBufLoops_apply_low,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *PVBufLoops_get_low(PVBufLoops *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->low,self->dsp.low);
}

static int PVBufLoops_set_low(PVBufLoops *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete PV controls.");
        return -1;
    }

    PyObject *result = PVBufLoops_setLow(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void PVBufLoops_apply_high(void *object, double value, const asig_stream *source)
{
    pv_error(asig_pv_buf_loops_set_high(object,value,source));
}

static PyObject *PVBufLoops_setHigh(PVBufLoops *self, PyObject *arg)
{
    return Asig_SetParameter(arg,&self->high,PVBufLoops_apply_high,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *PVBufLoops_get_high(PVBufLoops *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->high,self->dsp.high);
}

static int PVBufLoops_set_high(PVBufLoops *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete PV controls.");
        return -1;
    }

    PyObject *result = PVBufLoops_setHigh(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVBufLoops_setMode(PVBufLoops *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (value < INT_MIN || value > INT_MAX)
    {
        PyErr_SetString(PyExc_OverflowError,"PV mode exceeds int range.");
        return NULL;
    }

    if (value < 0 || value > 6)
    {
        Py_RETURN_NONE;
    }

    if (pv_error(asig_pv_buf_loops_set_mode(&self->dsp,(int)value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *PVBufLoops_reset(PVBufLoops *self, PyObject *ignored)
{
    (void)ignored;
    asig_pv_buf_loops_reset(&self->dsp);
    Py_RETURN_NONE;
}

static PyObject *PVBufLoops_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *low = NULL;
    PyObject *high = NULL;
    int mode = 0;
    double length = 1;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"input", "low", "high", "mode", "length", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"O|OOid",keywords,&input, &low, &high, &mode, &length))
    {
        return NULL;
    }

    PVBufLoops *self = (PVBufLoops *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_stream = PVStream_fromObject(input,asig_server_get_sample_rate(server),asig_server_get_buffer_size(
        server
    ));
    if (!self->input_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input = Py_NewRef(input);
    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (pv_error(asig_pv_buf_loops_init_from_server(
        &self->dsp,
        server,
        self->input_stream->core,
        length,
        &state->rand_seed,
        NULL
    )) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->pv_stream = pv_output(&self->dsp.base.pv,(PyObject *)self);
    if (!self->pv_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (low)
    {
        PyObject *result = PVBufLoops_setLow(self,low);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (high)
    {
        PyObject *result = PVBufLoops_setHigh(self,high);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    asig_pv_buf_loops_set_mode(&self->dsp,mode);
    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(PVBufLoops_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for PVBufLoops. */
static PyGetSetDef PVBufLoops_getset[] = {
    {"input",(getter)PVBufLoops_get_input,(setter)PVBufLoops_set_input,NULL,NULL},
    {"low",(getter)PVBufLoops_get_low,(setter)PVBufLoops_set_low,NULL,NULL},
    {"high",(getter)PVBufLoops_get_high,(setter)PVBufLoops_set_high,NULL,NULL},
    {NULL}
};

/* Immutable binding identities for PVBufLoops. */
static PyMemberDef PVBufLoops_members[] = {
    {"server",T_OBJECT_EX,offsetof(PVBufLoops,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(PVBufLoops,stream),READONLY,"stream."},
    {"pv_stream",T_OBJECT_EX,offsetof(PVBufLoops,pv_stream),READONLY,"pv_stream."},
    {NULL}
};

/* Public configuration and scheduling methods for PVBufLoops. */
static PyMethodDef PVBufLoops_methods[] = {
    {"getServer",(PyCFunction)PVBufLoops_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)PVBufLoops_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)PVBufLoops_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)PVBufLoops_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"_getPVStream",(PyCFunction)PVBufLoops_getPVStream,METH_NOARGS,"_getPVStream."},
    {"setInput",(PyCFunction)PVBufLoops_setInput,METH_O,"setInput."},
    {"setLow",(PyCFunction)PVBufLoops_setLow,METH_O,"setLow."},
    {"setHigh",(PyCFunction)PVBufLoops_setHigh,METH_O,"setHigh."},
    {"setMode",(PyCFunction)PVBufLoops_setMode,METH_O,"setMode."},
    {"reset",(PyCFunction)PVBufLoops_reset,METH_NOARGS,"reset."},
    {NULL}
};

/* Heap-type lifecycle and protocol for PVBufLoops. */
static PyType_Slot PVBufLoopsType_slots[] = {
    {Py_tp_dealloc,PVBufLoops_dealloc},
    {Py_tp_traverse,PVBufLoops_traverse},
    {Py_tp_clear,PVBufLoops_clear},
    {Py_tp_getset,PVBufLoops_getset},
    {Py_tp_members,PVBufLoops_members},
    {Py_tp_methods,PVBufLoops_methods},
    {Py_tp_new,PVBufLoops_new},
    {0,NULL}
};

/* Public base-object identity for PVBufLoops. */
static PyType_Spec PVBufLoopsType_spec = {
    "_pyo.PVBufLoops_base",sizeof(PVBufLoops),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,PVBufLoopsType_slots
};

PyTypeObject *PyoCreatePVBufLoopsType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&PVBufLoopsType_spec,NULL);
}

/*****************/
/** PVBufTabLoops **/
/*****************/
/* Python provider ownership and concrete native PVBufTabLoops state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PVStream *pv_stream;
    PyObject *input;
    PVStream *input_stream;
    PyObject *speed;
    TableStream *speed_stream;
    asig_pv_buf_tab_loops dsp;
    asig_status last_status;
} PVBufTabLoops;

static void PVBufTabLoops_compute(PVBufTabLoops *self)
{
    asig_status status = asig_pv_buf_tab_loops_prepare_input(&self->dsp, self->input_stream->core);
    if (status == ASIG_OK)
    {
        status = asig_pv_buf_tab_loops_process(&self->dsp);
    }
    else
    {
        self->dsp.base.pv.valid = 0;
    }

    pv_report(&self->last_status,status);
}

static int PVBufTabLoops_traverse(PVBufTabLoops *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->pv_stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->speed);
    Py_VISIT(self->speed_stream);

    return 0;
}

static int PVBufTabLoops_clear(PVBufTabLoops *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    PVStream_detach(self->pv_stream);
    asig_pv_buf_tab_loops_destroy(&self->dsp);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Py_CLEAR(self->speed_stream);
    Py_CLEAR(self->speed);
    Py_CLEAR(self->pv_stream);
    Py_CLEAR(self->server);

    return 0;
}

static void PVBufTabLoops_dealloc(PVBufTabLoops *self)
{
    pyo_GC_UNTRACK(self);
    PVBufTabLoops_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *PVBufTabLoops_getServer(PVBufTabLoops *self)
{
    GET_SERVER
}

static PyObject *PVBufTabLoops_getStream(PVBufTabLoops *self)
{
    GET_STREAM
}

static PyObject *PVBufTabLoops_getPVStream(PVBufTabLoops *self)
{
    return Py_NewRef(self->pv_stream);
}

static PyObject *PVBufTabLoops_play(PVBufTabLoops *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );
    if (result)
    {
        asig_pv_buf_tab_loops_rewind(&self->dsp);
    }

    return result;
}

static PyObject *PVBufTabLoops_stop(PVBufTabLoops *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream,self->dsp.base.sr,self->dsp.base.bufsize,args,kwds);
}

static PyObject *PVBufTabLoops_setInput(PVBufTabLoops *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete spectral input.");
        return NULL;
    }

    PVStream *replacement = PVStream_fromObject(arg,self->dsp.base.sr,self->dsp.base.bufsize);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_buf_tab_loops_prepare_input(&self->dsp,replacement->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->input;
    PVStream *previous_stream = self->input_stream;
    self->input = Py_NewRef(arg);
    self->input_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVBufTabLoops_get_input(PVBufTabLoops *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input);
}

static int PVBufTabLoops_set_input(PVBufTabLoops *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVBufTabLoops_setInput(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVBufTabLoops_setSpeed(PVBufTabLoops *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete PV tables.");
        return NULL;
    }

    TableStream *replacement = Asig_GetTable(arg);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_buf_tab_loops_set_speed(&self->dsp,replacement->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->speed;
    TableStream *previous_stream = self->speed_stream;
    self->speed = Py_NewRef(arg);
    self->speed_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVBufTabLoops_get_speed(PVBufTabLoops *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->speed);
}

static int PVBufTabLoops_set_speed(PVBufTabLoops *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVBufTabLoops_setSpeed(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVBufTabLoops_reset(PVBufTabLoops *self, PyObject *ignored)
{
    (void)ignored;
    asig_pv_buf_tab_loops_reset(&self->dsp);
    Py_RETURN_NONE;
}

static PyObject *PVBufTabLoops_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *speed;
    double length = 1;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"input", "speed", "length", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"OO|d",keywords,&input, &speed, &length))
    {
        return NULL;
    }

    PVBufTabLoops *self = (PVBufTabLoops *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_stream = PVStream_fromObject(input,asig_server_get_sample_rate(server),asig_server_get_buffer_size(
        server
    ));
    if (!self->input_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input = Py_NewRef(input);
    self->speed_stream = Asig_GetTable(speed);
    if (!self->speed_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->speed = Py_NewRef(speed);
    if (pv_error(asig_pv_buf_tab_loops_init_from_server(
        &self->dsp,
        server,
        self->input_stream->core,
        self->speed_stream->core,
        length,
        NULL
    )) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->pv_stream = pv_output(&self->dsp.base.pv,(PyObject *)self);
    if (!self->pv_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(PVBufTabLoops_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for PVBufTabLoops. */
static PyGetSetDef PVBufTabLoops_getset[] = {
    {"input",(getter)PVBufTabLoops_get_input,(setter)PVBufTabLoops_set_input,NULL,NULL},
    {"speed",(getter)PVBufTabLoops_get_speed,(setter)PVBufTabLoops_set_speed,NULL,NULL},
    {NULL}
};

/* Immutable binding identities for PVBufTabLoops. */
static PyMemberDef PVBufTabLoops_members[] = {
    {"server",T_OBJECT_EX,offsetof(PVBufTabLoops,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(PVBufTabLoops,stream),READONLY,"stream."},
    {"pv_stream",T_OBJECT_EX,offsetof(PVBufTabLoops,pv_stream),READONLY,"pv_stream."},
    {NULL}
};

/* Public configuration and scheduling methods for PVBufTabLoops. */
static PyMethodDef PVBufTabLoops_methods[] = {
    {"getServer",(PyCFunction)PVBufTabLoops_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)PVBufTabLoops_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)PVBufTabLoops_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)PVBufTabLoops_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"_getPVStream",(PyCFunction)PVBufTabLoops_getPVStream,METH_NOARGS,"_getPVStream."},
    {"setInput",(PyCFunction)PVBufTabLoops_setInput,METH_O,"setInput."},
    {"setSpeed",(PyCFunction)PVBufTabLoops_setSpeed,METH_O,"setSpeed."},
    {"reset",(PyCFunction)PVBufTabLoops_reset,METH_NOARGS,"reset."},
    {NULL}
};

/* Heap-type lifecycle and protocol for PVBufTabLoops. */
static PyType_Slot PVBufTabLoopsType_slots[] = {
    {Py_tp_dealloc,PVBufTabLoops_dealloc},
    {Py_tp_traverse,PVBufTabLoops_traverse},
    {Py_tp_clear,PVBufTabLoops_clear},
    {Py_tp_getset,PVBufTabLoops_getset},
    {Py_tp_members,PVBufTabLoops_members},
    {Py_tp_methods,PVBufTabLoops_methods},
    {Py_tp_new,PVBufTabLoops_new},
    {0,NULL}
};

/* Public base-object identity for PVBufTabLoops. */
static PyType_Spec PVBufTabLoopsType_spec = {
    "_pyo.PVBufTabLoops_base",sizeof(PVBufTabLoops),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,PVBufTabLoopsType_slots
};

PyTypeObject *PyoCreatePVBufTabLoopsType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&PVBufTabLoopsType_spec,NULL);
}

/*****************/
/** PVMix **/
/*****************/
/* Python provider ownership and concrete native PVMix state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PVStream *pv_stream;
    PyObject *input;
    PVStream *input_stream;
    PyObject *input2;
    PVStream *input2_stream;
    asig_pv_mix dsp;
    asig_status last_status;
} PVMix;

static void PVMix_compute(PVMix *self)
{
    asig_status status = asig_pv_mix_prepare_input(&self->dsp, self->input_stream->core, self->input2_stream->core);
    if (status == ASIG_OK)
    {
        status = asig_pv_mix_process(&self->dsp);
    }
    else
    {
        self->dsp.base.pv.valid = 0;
    }

    pv_report(&self->last_status,status);
}

static int PVMix_traverse(PVMix *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->pv_stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->input2);
    Py_VISIT(self->input2_stream);

    return 0;
}

static int PVMix_clear(PVMix *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    PVStream_detach(self->pv_stream);
    asig_pv_mix_destroy(&self->dsp);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Py_CLEAR(self->input2_stream);
    Py_CLEAR(self->input2);
    Py_CLEAR(self->pv_stream);
    Py_CLEAR(self->server);

    return 0;
}

static void PVMix_dealloc(PVMix *self)
{
    pyo_GC_UNTRACK(self);
    PVMix_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *PVMix_getServer(PVMix *self)
{
    GET_SERVER
}

static PyObject *PVMix_getStream(PVMix *self)
{
    GET_STREAM
}

static PyObject *PVMix_getPVStream(PVMix *self)
{
    return Py_NewRef(self->pv_stream);
}

static PyObject *PVMix_play(PVMix *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );

    return result;
}

static PyObject *PVMix_stop(PVMix *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream,self->dsp.base.sr,self->dsp.base.bufsize,args,kwds);
}

static PyObject *PVMix_setInput(PVMix *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete spectral input.");
        return NULL;
    }

    PVStream *replacement = PVStream_fromObject(arg,self->dsp.base.sr,self->dsp.base.bufsize);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_mix_prepare_input(&self->dsp,replacement->core, self->input2_stream->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->input;
    PVStream *previous_stream = self->input_stream;
    self->input = Py_NewRef(arg);
    self->input_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVMix_get_input(PVMix *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input);
}

static int PVMix_set_input(PVMix *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVMix_setInput(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVMix_setInput2(PVMix *self, PyObject *arg)
{
    if (!arg)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete spectral input.");
        return NULL;
    }

    PVStream *replacement = PVStream_fromObject(arg,self->dsp.base.sr,self->dsp.base.bufsize);
    if (!replacement)
    {
        return NULL;
    }

    if (pv_error(asig_pv_mix_prepare_input(&self->dsp,self->input_stream->core, replacement->core)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->input2;
    PVStream *previous_stream = self->input2_stream;
    self->input2 = Py_NewRef(arg);
    self->input2_stream = replacement;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *PVMix_get_input2(PVMix *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input2);
}

static int PVMix_set_input2(PVMix *self, PyObject *value, void *closure)
{
    (void)closure;
    PyObject *result = PVMix_setInput2(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PVMix_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *input2;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"input", "input2", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"OO",keywords,&input, &input2))
    {
        return NULL;
    }

    PVMix *self = (PVMix *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_stream = PVStream_fromObject(input,asig_server_get_sample_rate(server),asig_server_get_buffer_size(
        server
    ));
    if (!self->input_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input = Py_NewRef(input);
    self->input2_stream = PVStream_fromObject(input2,asig_server_get_sample_rate(server),asig_server_get_buffer_size(
        server
    ));
    if (!self->input2_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input2 = Py_NewRef(input2);
    if (pv_error(asig_pv_mix_init_from_server(
        &self->dsp,
        server,
        self->input_stream->core,
        self->input2_stream->core,
        NULL
    )) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->pv_stream = pv_output(&self->dsp.base.pv,(PyObject *)self);
    if (!self->pv_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(PVMix_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for PVMix. */
static PyGetSetDef PVMix_getset[] = {
    {"input",(getter)PVMix_get_input,(setter)PVMix_set_input,NULL,NULL},
    {"input2",(getter)PVMix_get_input2,(setter)PVMix_set_input2,NULL,NULL},
    {NULL}
};

/* Immutable binding identities for PVMix. */
static PyMemberDef PVMix_members[] = {
    {"server",T_OBJECT_EX,offsetof(PVMix,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(PVMix,stream),READONLY,"stream."},
    {"pv_stream",T_OBJECT_EX,offsetof(PVMix,pv_stream),READONLY,"pv_stream."},
    {NULL}
};

/* Public configuration and scheduling methods for PVMix. */
static PyMethodDef PVMix_methods[] = {
    {"getServer",(PyCFunction)PVMix_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)PVMix_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)PVMix_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)PVMix_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"_getPVStream",(PyCFunction)PVMix_getPVStream,METH_NOARGS,"_getPVStream."},
    {"setInput",(PyCFunction)PVMix_setInput,METH_O,"setInput."},
    {"setInput2",(PyCFunction)PVMix_setInput2,METH_O,"setInput2."},
    {NULL}
};

/* Heap-type lifecycle and protocol for PVMix. */
static PyType_Slot PVMixType_slots[] = {
    {Py_tp_dealloc,PVMix_dealloc},
    {Py_tp_traverse,PVMix_traverse},
    {Py_tp_clear,PVMix_clear},
    {Py_tp_getset,PVMix_getset},
    {Py_tp_members,PVMix_members},
    {Py_tp_methods,PVMix_methods},
    {Py_tp_new,PVMix_new},
    {0,NULL}
};

/* Public base-object identity for PVMix. */
static PyType_Spec PVMixType_spec = {
    "_pyo.PVMix_base",sizeof(PVMix),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,PVMixType_slots
};

PyTypeObject *PyoCreatePVMixType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&PVMixType_spec,NULL);
}
