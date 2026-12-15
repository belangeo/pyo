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
#include "pyomodule.h"
#include "streammodule.h"

static int Stream_traverse(Stream *self, visitproc visit, void *arg)
{

    return 0;
}

static int Stream_clear(Stream *self)
{
    self->object = NULL;

    return 0;
}

static void Stream_dealloc(Stream*self)
{
    pyo_GC_UNTRACK(self);
    if (self->core)
    {
        self->core->data = NULL;
    }

    Stream_clear(self);
    Py_TYPE(self)->tp_free((PyObject*)self);
}

int Stream_getStreamId(Stream *self)
{

    return self->core ? self->core->sid : self->sid;
}

MYFLT * Stream_getData(Stream *self)
{

    return self->core ? (MYFLT *)self->core->data : NULL;
}

void Stream_setFunctionPtr(Stream *self, void (*ptr)(void *))
{
    self->funcptr = ptr;
}

static void Stream_callFunction(Stream *self)
{
    if (!self->funcptr || !self->object)
    {
        return;
    }

    (*self->funcptr)(self->object);

    // Some stream implementations still call Python APIs internally.
    // In debug Python builds, leaving an exception pending here can
    // trip assertions in the next unrelated Python API call.
    if (PyErr_Occurred())
    {
        PyErr_Print();
    }
}

static void Stream_core_process(void *object)
{
    Stream_callFunction((Stream *)object);
}

static void Stream_core_duration(void *object)
{
    Stream *self = object;
    PyObject *owner = Stream_getStreamObject(self);
    if (!owner)
    {
        PyErr_Print();
        return;
    }

    PYO_CALL_METHOD(owner, "stop", NULL);
    Py_DECREF(owner);
}

static void Stream_core_retain(void *object)
{
    Stream *self = object;
    Py_INCREF(self);
    Py_INCREF(self->object);
}

static void Stream_core_release(void *object)
{
    Stream *self = object;
    Py_DECREF(self->object);
    Py_DECREF(self);
}

void Stream_bindCore(Stream *self, asig_stream *core)
{
    self->core = core;
    core->sid = self->sid;
    core->object = self;
    core->process = Stream_core_process;
    core->on_duration = Stream_core_duration;
    core->retain = Stream_core_retain;
    core->release = Stream_core_release;
}

void Stream_unbindCore(Stream *self)
{
    if (self->core)
    {
        self->sid = self->core->sid;
        self->channel = self->core->chnl;
        self->core->object = NULL;
        self->core->process = self->core->on_duration = NULL;
        self->core->retain = self->core->release = NULL;
    }

    self->core = NULL;
    self->object = NULL;
    self->funcptr = NULL;
}

static PyObject * Stream_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    Stream *self = (Stream *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    self->sid = -1;

    return (PyObject *)self;
}

static PyObject * Stream_getValue(Stream *self)
{
    if (!self->core || !self->core->data || self->core->bufsize <= 0)
    {
        PyErr_SetString(PyExc_RuntimeError, "Stream has no live sample buffer.");
        return NULL;
    }

    return Py_BuildValue(TYPE_F, self->core->data[self->core->bufsize - 1]);
}

static PyObject * Stream_getId(Stream *self)
{

    return Py_BuildValue("i", Stream_getStreamId(self));
}

static PyObject * Stream_getOutputChnl(Stream *self)
{

    return Py_BuildValue("i", self->core ? self->core->chnl : self->channel);
}

PyObject * Stream_getStreamObject(Stream *self)
{
    if (!self->object)
    {
        PyErr_SetString(PyExc_RuntimeError, "Stream owner is no longer alive.");
        return NULL;
    }

    Py_INCREF(self->object);

    return self->object;
}

PyObject * Stream_isPlaying(Stream *self)
{
    if (self->core && self->core->active)
    {
        Py_INCREF(Py_True);
        return Py_True;
    }
    else
    {
        Py_INCREF(Py_False);
        return Py_False;
    }
}

PyObject * Stream_isOutputting(Stream *self)
{
    if (self->core && self->core->todac)
    {
        Py_INCREF(Py_True);
        return Py_True;
    }
    else
    {
        Py_INCREF(Py_False);
        return Py_False;
    }
}

static PyMethodDef Stream_methods[] =
{
    {"getValue", (PyCFunction)Stream_getValue, METH_NOARGS, "Returns the first sample of the current buffer."},
    {"getId", (PyCFunction)Stream_getId, METH_NOARGS, "Returns the ID of assigned to this stream."},
    {"getOutputChannel", (PyCFunction)Stream_getOutputChnl, METH_NOARGS, "Returns the output channel number, starting at 0."},
    {"getStreamObject", (PyCFunction)Stream_getStreamObject, METH_NOARGS, "Returns the object associated with this stream."},
    {
        "isPlaying", (PyCFunction)Stream_isPlaying, METH_NOARGS, "Returns True if the stream is playing, otherwise, returns False."
    }
    ,
    {
        "isOutputting", (PyCFunction)Stream_isOutputting, METH_NOARGS, "Returns True if the stream outputs to dac, otherwise, returns False."
    }
    ,
    {NULL}  /*Sentinel */
};

static PyType_Slot StreamType_slots[] =
{
    {Py_tp_dealloc, Stream_dealloc},
    {Py_tp_doc, "\n\
Audio stream objects. For internal use only. \n\n\
A Stream object must never be instantiated by the user. \n\n\
A Stream is a mono buffer of audio samples. It is used to pass \n\
audio between objects and the server. A PyoObject can manage many \n\
streams if, for example, a list is given to a parameter. \n\n\
A Sine object with only one stream:\n\n\
    a = Sine(freq=1000)\n\n\
    len(a)\n\n\
    1\n\n\n\
A Sine object with four streams:\n\n\
    a = Sine(freq=[250,500,750,100])\n\n\
    len(a)\n\n\
    4\n\n\n\
The first stream of this object contains the samples from the 250Hz waveform.\n\
The second stream contains the samples from the 500Hz waveform, and so on.\n\n\
User can call a specific stream of an object by giving the position of the stream\n\
between brackets, beginning at 0. To retrieve only the third stream of our object:\n\n\
    a[2].out()\n\n\
The method getStreamObject() can be called on a Stream object to retrieve the \n\
XXX_base object associated with this Stream. This method can be used by developers who\n\
are debugging their programs!\n\n\
"},
    {Py_tp_traverse, Stream_traverse},
    {Py_tp_clear, Stream_clear},
    {Py_tp_methods, Stream_methods},
    {Py_tp_new, Stream_new},
    {0, NULL}
};

static PyType_Spec StreamType_spec =
{
    "pyo.Stream",
    sizeof(Stream),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    StreamType_slots
};

PyTypeObject * PyoCreateStreamType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &StreamType_spec, NULL);
}
/************************/
/* TriggerStream object */
/************************/
static int TriggerStream_traverse(TriggerStream *self, visitproc visit, void *arg)
{
    Py_VISIT(self->owner);
    return 0;
}

static int TriggerStream_clear(TriggerStream *self)
{
    self->data = NULL;
    Py_CLEAR(self->owner);
    return 0;
}

static void TriggerStream_dealloc(TriggerStream *self)
{
    PyObject_GC_UnTrack(self);
    TriggerStream_clear(self);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

MYFLT *
TriggerStream_getData(TriggerStream *self)
{
    return (MYFLT *)self->data;
}

void
TriggerStream_setData(TriggerStream *self, MYFLT *data)
{
    self->data = data;
}

static PyType_Slot TriggerStreamType_slots[] =
{
    {Py_tp_dealloc, TriggerStream_dealloc},
    {Py_tp_traverse, TriggerStream_traverse},
    {Py_tp_clear, TriggerStream_clear},
    {Py_tp_doc, "\n\
    Trigger stream object. For internal use only. \n\n\
    "},
    {Py_tp_new, PyType_GenericNew},
    {0, NULL}
};

static PyType_Spec TriggerStreamType_spec =
{
    "pyo.TriggerStream",
    sizeof(TriggerStream),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TriggerStreamType_slots
};

PyTypeObject *
PyoCreateTriggerStreamType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TriggerStreamType_spec, NULL);
}
