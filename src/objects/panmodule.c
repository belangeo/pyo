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

/* Convert native failures without committing Python ownership. */
static int pan_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid panning configuration, component or connection.");
    }

    return -1;
}

/* Snapshot providers and resolve retained live streams entirely outside rendering. */
static int pan_prepare_inputs(
    PyObject *input,
    int frames,
    PyObject **owners,
    PyObject **streams,
    const asig_stream ***descriptors
)
{
    if (!PyList_Check(input))
    {
        PyErr_SetString(PyExc_TypeError, "Panning input must be a list of audio providers.");

        return -1;
    }

    Py_ssize_t count = PyList_GET_SIZE(input);
    if (count > INT_MAX || (size_t)count > SIZE_MAX / sizeof(asig_stream *))
    {
        PyErr_SetString(PyExc_ValueError, "Too many panning inputs.");

        return -1;
    }

    *owners = PyList_AsTuple(input);
    *streams = PyTuple_New(count);
    *descriptors = count ? PyMem_Malloc((size_t)count * sizeof(**descriptors)) : NULL;
    if (!*owners || !*streams || (count && !*descriptors))
    {
        Py_CLEAR(*owners);
        Py_CLEAR(*streams);
        PyMem_Free(*descriptors);
        *descriptors = NULL;
        PyErr_NoMemory();

        return -1;
    }

    for (Py_ssize_t i = 0; i < count; i++)
    {
        Stream *stream = Asig_GetStream(PyTuple_GET_ITEM(*owners, i), frames);
        if (!stream)
        {
            Py_CLEAR(*owners);
            Py_CLEAR(*streams);
            PyMem_Free(*descriptors);
            *descriptors = NULL;

            return -1;
        }

        PyTuple_SET_ITEM(*streams, i, (PyObject *)stream);
        (*descriptors)[i] = stream->core;
    }

    return 0;
}

/* Python ownership and concrete native Panner state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter input;
    AsigParameter pan;
    AsigParameter spread;
    asig_panner dsp;
} Panner;

static void Panner_compute(Panner *self)
{
    asig_panner_process(&self->dsp);
}

static int Panner_traverse(Panner *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->pan.object);
    Py_VISIT(self->pan.stream);
    Py_VISIT(self->spread.object);
    Py_VISIT(self->spread.stream);

    return 0;
}

static int Panner_clear(Panner *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_panner_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->pan);
    Asig_ClearParameter(&self->spread);
    Py_CLEAR(self->server);

    return 0;
}

static void Panner_dealloc(Panner *self)
{
    pyo_GC_UNTRACK(self);
    Panner_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Panner_getServer(Panner *self)
{
    GET_SERVER
}

static PyObject *Panner_getStream(Panner *self)
{
    GET_STREAM
}

static PyObject *Panner_play(Panner *self, PyObject *args, PyObject *kwds)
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

static PyObject *Panner_stop(Panner *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *Panner_setInput(Panner *self, PyObject *arg)
{
    Stream *stream = Asig_GetStream(arg, self->dsp.base.bufsize);
    if (!stream)
    {
        return NULL;
    }

    if (pan_error(asig_panner_set_input(&self->dsp, stream->core)) < 0)
    {
        Py_DECREF(stream);
        return NULL;
    }

    AsigParameter previous = self->input;
    self->input.object = Py_NewRef(arg);
    self->input.stream = stream;
    Asig_ClearParameter(&previous);
    Py_RETURN_NONE;
}

static PyObject *Panner_get_input(Panner *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input.object);
}

static int Panner_set_input(Panner *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a connection.");
        return -1;
    }

    PyObject *result = Panner_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Panner_apply_pan(void *object, double value, const asig_stream *source)
{
    Panner *self = object;
    pan_error(asig_panner_set_pan(&self->dsp, value, source));
}

static PyObject *Panner_setPan(Panner *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->pan, Panner_apply_pan, self, self->dsp.base.bufsize);
}

static PyObject *Panner_get_pan(Panner *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->pan, self->dsp.pan);
}

static int Panner_set_pan(Panner *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a connection.");
        return -1;
    }

    PyObject *result = Panner_setPan(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Panner_apply_spread(void *object, double value, const asig_stream *source)
{
    Panner *self = object;
    pan_error(asig_panner_set_spread(&self->dsp, value, source));
}

static PyObject *Panner_setSpread(Panner *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->spread, Panner_apply_spread, self, self->dsp.base.bufsize);
}

static PyObject *Panner_get_spread(Panner *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->spread, self->dsp.spread);
}

static int Panner_set_spread(Panner *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a connection.");
        return -1;
    }

    PyObject *result = Panner_setSpread(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Panner_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *pan = NULL, *spread = NULL;
    int outputs = 2;
    /* Preserve the public argument order and names. */
    static char *keywords[] = {"input", "outs", "pan", "spread", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|iOO", keywords, &input, &outputs, &pan, &spread))
    {
        return NULL;
    }

    Panner *self = (Panner *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input.stream = Asig_GetStream(input, asig_server_get_buffer_size(server));
    if (!self->input.stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input.object = Py_NewRef(input);
    asig_status status = asig_panner_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        outputs < 1 ? 1 : outputs,
        NULL
    );
    if (pan_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Panner_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (pan)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setPan", pan);
    }

    if (spread)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setSpread", spread);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for Panner. */
static PyGetSetDef Panner_getset[] = {
    {"input", (getter)Panner_get_input, (setter)Panner_set_input, NULL, NULL},
    {"pan", (getter)Panner_get_pan, (setter)Panner_set_pan, NULL, NULL},
    {"spread", (getter)Panner_get_spread, (setter)Panner_set_spread, NULL, NULL},
    {NULL}
};

/* Immutable binding identities. */
static PyMemberDef Panner_members[] = {
    {"server", T_OBJECT_EX, offsetof(Panner, server), READONLY, "server."},
    {"stream", T_OBJECT_EX, offsetof(Panner, stream), READONLY, "stream."},
    {NULL}
};

/* Public scheduling, connection and arithmetic methods. */
static PyMethodDef Panner_methods[] = {
    {"getServer", (PyCFunction)Panner_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Panner_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Panner_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Panner_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setInput", (PyCFunction)Panner_setInput, METH_O, "setInput."},
    {"setPan", (PyCFunction)Panner_setPan, METH_O, "setPan."},
    {"setSpread", (PyCFunction)Panner_setSpread, METH_O, "setSpread."},
    {NULL}
};

/* Python heap type lifecycle. */
static PyType_Slot PannerType_slots[] = {
    {Py_tp_dealloc, Panner_dealloc},
    {Py_tp_traverse, Panner_traverse},
    {Py_tp_clear, Panner_clear},
    {Py_tp_getset, Panner_getset},
    {Py_tp_members, Panner_members},
    {Py_tp_methods, Panner_methods},
    {Py_tp_new, Panner_new},
    {0, NULL}
};

/* Public base type name and size. */
static PyType_Spec PannerType_spec = {
    "_pyo.Panner_base", sizeof(Panner), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, PannerType_slots
};

PyTypeObject *PyoCreatePannerType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &PannerType_spec, NULL);
}

/* Python ownership and concrete native Pan state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_pan dsp;
} Pan;

static void Pan_compute(Pan *self)
{
    asig_pan_process(&self->dsp);
}

static int Pan_traverse(Pan *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->producer);

    return 0;
}

static int Pan_clear(Pan *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_pan_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->producer);
    Py_CLEAR(self->server);

    return 0;
}

static void Pan_dealloc(Pan *self)
{
    pyo_GC_UNTRACK(self);
    Pan_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Pan_getServer(Pan *self)
{
    GET_SERVER
}

static PyObject *Pan_getStream(Pan *self)
{
    GET_STREAM
}

static PyObject *Pan_play(Pan *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 0);
}

static PyObject *Pan_stop(Pan *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.output.base, args, kwds);
}

static PyObject *Pan_setMul(Pan *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *Pan_setAdd(Pan *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *Pan_setDiv(Pan *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *Pan_setSub(Pan *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *Pan_multiply(Pan *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Pan_add(Pan *self, PyObject *arg)
{
    ADD
}

static PyObject *Pan_sub(Pan *self, PyObject *arg)
{
    SUB
}

static PyObject *Pan_div(Pan *self, PyObject *arg)
{
    DIV
}

static PyObject *Pan_inplace_multiply(Pan *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Pan_inplace_add(Pan *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Pan_inplace_sub(Pan *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Pan_inplace_div(Pan *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Pan_get_mul(Pan *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.output.base.mul);
}

static int Pan_set_mul(Pan *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Pan_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Pan_get_add(Pan *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.output.base.add);
}

static int Pan_set_add(Pan *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Pan_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Pan_out(Pan *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 1);
}

static PyObject *Pan_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer, *mul = NULL, *add = NULL;
    int channel;
    /* Preserve the public component constructor keywords. */
    static char *keywords[] = {"mainSplitter", "chnl", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "Oi|OO", keywords, &producer, &channel, &mul, &add))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_PANNER)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a Panner producer.");
        return NULL;
    }

    Panner *owner = (Panner *)producer;
    Pan *self = (Pan *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    self->producer = Py_NewRef(producer);
    INIT_OBJECT_COMMON_DSP
    if (pan_error(asig_pan_init(&self->dsp, &owner->dsp, (size_t)channel, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Pan_compute));
    Stream_bindCore(self->stream, &self->dsp.output.base.stream);
    if (mul)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMul", mul);
    }

    if (add)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAdd", add);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for Pan. */
static PyGetSetDef Pan_getset[] = {
    {"mul", (getter)Pan_get_mul, (setter)Pan_set_mul, NULL, NULL},
    {"add", (getter)Pan_get_add, (setter)Pan_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities. */
static PyMemberDef Pan_members[] = {
    {"server", T_OBJECT_EX, offsetof(Pan, server), READONLY, "server."},
    {"stream", T_OBJECT_EX, offsetof(Pan, stream), READONLY, "stream."},
    {NULL}
};

/* Public scheduling, connection and arithmetic methods. */
static PyMethodDef Pan_methods[] = {
    {"getServer", (PyCFunction)Pan_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Pan_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Pan_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Pan_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Pan_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Pan_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Pan_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)Pan_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)Pan_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Python heap type lifecycle. */
static PyType_Slot PanType_slots[] = {
    {Py_tp_dealloc, Pan_dealloc},
    {Py_tp_traverse, Pan_traverse},
    {Py_tp_clear, Pan_clear},
    {Py_tp_getset, Pan_getset},
    {Py_tp_members, Pan_members},
    {Py_tp_methods, Pan_methods},
    {Py_tp_new, Pan_new},
    {Py_nb_multiply, Pan_multiply},
    {Py_nb_add, Pan_add},
    {Py_nb_subtract, Pan_sub},
    {Py_nb_true_divide, Pan_div},
    {Py_nb_inplace_multiply, Pan_inplace_multiply},
    {Py_nb_inplace_add, Pan_inplace_add},
    {Py_nb_inplace_subtract, Pan_inplace_sub},
    {Py_nb_inplace_true_divide, Pan_inplace_div},
    {0, NULL}
};

/* Public base type name and size. */
static PyType_Spec PanType_spec = {
    "_pyo.Pan_base", sizeof(Pan), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, PanType_slots
};

PyTypeObject *PyoCreatePanType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &PanType_spec, NULL);
}

/* Python ownership and concrete native SPanner state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter input;
    AsigParameter pan;
    asig_s_panner dsp;
} SPanner;

static void SPanner_compute(SPanner *self)
{
    asig_s_panner_process(&self->dsp);
}

static int SPanner_traverse(SPanner *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->pan.object);
    Py_VISIT(self->pan.stream);

    return 0;
}

static int SPanner_clear(SPanner *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_s_panner_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->pan);
    Py_CLEAR(self->server);

    return 0;
}

static void SPanner_dealloc(SPanner *self)
{
    pyo_GC_UNTRACK(self);
    SPanner_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *SPanner_getServer(SPanner *self)
{
    GET_SERVER
}

static PyObject *SPanner_getStream(SPanner *self)
{
    GET_STREAM
}

static PyObject *SPanner_play(SPanner *self, PyObject *args, PyObject *kwds)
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

static PyObject *SPanner_stop(SPanner *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *SPanner_setInput(SPanner *self, PyObject *arg)
{
    Stream *stream = Asig_GetStream(arg, self->dsp.base.bufsize);
    if (!stream)
    {
        return NULL;
    }

    if (pan_error(asig_s_panner_set_input(&self->dsp, stream->core)) < 0)
    {
        Py_DECREF(stream);
        return NULL;
    }

    AsigParameter previous = self->input;
    self->input.object = Py_NewRef(arg);
    self->input.stream = stream;
    Asig_ClearParameter(&previous);
    Py_RETURN_NONE;
}

static PyObject *SPanner_get_input(SPanner *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input.object);
}

static int SPanner_set_input(SPanner *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a connection.");
        return -1;
    }

    PyObject *result = SPanner_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void SPanner_apply_pan(void *object, double value, const asig_stream *source)
{
    SPanner *self = object;
    pan_error(asig_s_panner_set_pan(&self->dsp, value, source));
}

static PyObject *SPanner_setPan(SPanner *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->pan, SPanner_apply_pan, self, self->dsp.base.bufsize);
}

static PyObject *SPanner_get_pan(SPanner *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->pan, self->dsp.pan);
}

static int SPanner_set_pan(SPanner *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a connection.");
        return -1;
    }

    PyObject *result = SPanner_setPan(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SPanner_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *pan = NULL;
    int outputs = 2;
    /* Preserve the public argument order and names. */
    static char *keywords[] = {"input", "outs", "pan", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|iO", keywords, &input, &outputs, &pan))
    {
        return NULL;
    }

    SPanner *self = (SPanner *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input.stream = Asig_GetStream(input, asig_server_get_buffer_size(server));
    if (!self->input.stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input.object = Py_NewRef(input);
    asig_status status = asig_s_panner_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        outputs < 1 ? 1 : outputs,
        NULL
    );
    if (pan_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(SPanner_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (pan)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setPan", pan);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for SPanner. */
static PyGetSetDef SPanner_getset[] = {
    {"input", (getter)SPanner_get_input, (setter)SPanner_set_input, NULL, NULL},
    {"pan", (getter)SPanner_get_pan, (setter)SPanner_set_pan, NULL, NULL},
    {NULL}
};

/* Immutable binding identities. */
static PyMemberDef SPanner_members[] = {
    {"server", T_OBJECT_EX, offsetof(SPanner, server), READONLY, "server."},
    {"stream", T_OBJECT_EX, offsetof(SPanner, stream), READONLY, "stream."},
    {NULL}
};

/* Public scheduling, connection and arithmetic methods. */
static PyMethodDef SPanner_methods[] = {
    {"getServer", (PyCFunction)SPanner_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)SPanner_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)SPanner_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)SPanner_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setInput", (PyCFunction)SPanner_setInput, METH_O, "setInput."},
    {"setPan", (PyCFunction)SPanner_setPan, METH_O, "setPan."},
    {NULL}
};

/* Python heap type lifecycle. */
static PyType_Slot SPannerType_slots[] = {
    {Py_tp_dealloc, SPanner_dealloc},
    {Py_tp_traverse, SPanner_traverse},
    {Py_tp_clear, SPanner_clear},
    {Py_tp_getset, SPanner_getset},
    {Py_tp_members, SPanner_members},
    {Py_tp_methods, SPanner_methods},
    {Py_tp_new, SPanner_new},
    {0, NULL}
};

/* Public base type name and size. */
static PyType_Spec SPannerType_spec = {
    "_pyo.SPanner_base", sizeof(SPanner), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, SPannerType_slots
};

PyTypeObject *PyoCreateSPannerType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SPannerType_spec, NULL);
}

/* Python ownership and concrete native SPan state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_s_pan dsp;
} SPan;

static void SPan_compute(SPan *self)
{
    asig_s_pan_process(&self->dsp);
}

static int SPan_traverse(SPan *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->producer);

    return 0;
}

static int SPan_clear(SPan *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_s_pan_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->producer);
    Py_CLEAR(self->server);

    return 0;
}

static void SPan_dealloc(SPan *self)
{
    pyo_GC_UNTRACK(self);
    SPan_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *SPan_getServer(SPan *self)
{
    GET_SERVER
}

static PyObject *SPan_getStream(SPan *self)
{
    GET_STREAM
}

static PyObject *SPan_play(SPan *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 0);
}

static PyObject *SPan_stop(SPan *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.output.base, args, kwds);
}

static PyObject *SPan_setMul(SPan *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *SPan_setAdd(SPan *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *SPan_setDiv(SPan *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *SPan_setSub(SPan *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *SPan_multiply(SPan *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *SPan_add(SPan *self, PyObject *arg)
{
    ADD
}

static PyObject *SPan_sub(SPan *self, PyObject *arg)
{
    SUB
}

static PyObject *SPan_div(SPan *self, PyObject *arg)
{
    DIV
}

static PyObject *SPan_inplace_multiply(SPan *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *SPan_inplace_add(SPan *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *SPan_inplace_sub(SPan *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *SPan_inplace_div(SPan *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *SPan_get_mul(SPan *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.output.base.mul);
}

static int SPan_set_mul(SPan *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = SPan_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SPan_get_add(SPan *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.output.base.add);
}

static int SPan_set_add(SPan *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = SPan_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SPan_out(SPan *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 1);
}

static PyObject *SPan_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer, *mul = NULL, *add = NULL;
    int channel;
    /* Preserve the public component constructor keywords. */
    static char *keywords[] = {"mainSplitter", "chnl", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "Oi|OO", keywords, &producer, &channel, &mul, &add))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_SPANNER)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a SPanner producer.");
        return NULL;
    }

    SPanner *owner = (SPanner *)producer;
    SPan *self = (SPan *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    self->producer = Py_NewRef(producer);
    INIT_OBJECT_COMMON_DSP
    if (pan_error(asig_s_pan_init(&self->dsp, &owner->dsp, (size_t)channel, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(SPan_compute));
    Stream_bindCore(self->stream, &self->dsp.output.base.stream);
    if (mul)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMul", mul);
    }

    if (add)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAdd", add);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for SPan. */
static PyGetSetDef SPan_getset[] = {
    {"mul", (getter)SPan_get_mul, (setter)SPan_set_mul, NULL, NULL},
    {"add", (getter)SPan_get_add, (setter)SPan_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities. */
static PyMemberDef SPan_members[] = {
    {"server", T_OBJECT_EX, offsetof(SPan, server), READONLY, "server."},
    {"stream", T_OBJECT_EX, offsetof(SPan, stream), READONLY, "stream."},
    {NULL}
};

/* Public scheduling, connection and arithmetic methods. */
static PyMethodDef SPan_methods[] = {
    {"getServer", (PyCFunction)SPan_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)SPan_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)SPan_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)SPan_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)SPan_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)SPan_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)SPan_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)SPan_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)SPan_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Python heap type lifecycle. */
static PyType_Slot SPanType_slots[] = {
    {Py_tp_dealloc, SPan_dealloc},
    {Py_tp_traverse, SPan_traverse},
    {Py_tp_clear, SPan_clear},
    {Py_tp_getset, SPan_getset},
    {Py_tp_members, SPan_members},
    {Py_tp_methods, SPan_methods},
    {Py_tp_new, SPan_new},
    {Py_nb_multiply, SPan_multiply},
    {Py_nb_add, SPan_add},
    {Py_nb_subtract, SPan_sub},
    {Py_nb_true_divide, SPan_div},
    {Py_nb_inplace_multiply, SPan_inplace_multiply},
    {Py_nb_inplace_add, SPan_inplace_add},
    {Py_nb_inplace_subtract, SPan_inplace_sub},
    {Py_nb_inplace_true_divide, SPan_inplace_div},
    {0, NULL}
};

/* Public base type name and size. */
static PyType_Spec SPanType_spec = {
    "_pyo.SPan_base", sizeof(SPan), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, SPanType_slots
};

PyTypeObject *PyoCreateSPanType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SPanType_spec, NULL);
}

/* Python ownership and concrete native Switcher state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter input;
    AsigParameter voice;
    asig_switcher dsp;
} Switcher;

static void Switcher_compute(Switcher *self)
{
    asig_switcher_process(&self->dsp);
}

static int Switcher_traverse(Switcher *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->voice.object);
    Py_VISIT(self->voice.stream);

    return 0;
}

static int Switcher_clear(Switcher *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_switcher_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->voice);
    Py_CLEAR(self->server);

    return 0;
}

static void Switcher_dealloc(Switcher *self)
{
    pyo_GC_UNTRACK(self);
    Switcher_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Switcher_getServer(Switcher *self)
{
    GET_SERVER
}

static PyObject *Switcher_getStream(Switcher *self)
{
    GET_STREAM
}

static PyObject *Switcher_play(Switcher *self, PyObject *args, PyObject *kwds)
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

static PyObject *Switcher_stop(Switcher *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *Switcher_setInput(Switcher *self, PyObject *arg)
{
    Stream *stream = Asig_GetStream(arg, self->dsp.base.bufsize);
    if (!stream)
    {
        return NULL;
    }

    if (pan_error(asig_switcher_set_input(&self->dsp, stream->core)) < 0)
    {
        Py_DECREF(stream);
        return NULL;
    }

    AsigParameter previous = self->input;
    self->input.object = Py_NewRef(arg);
    self->input.stream = stream;
    Asig_ClearParameter(&previous);
    Py_RETURN_NONE;
}

static PyObject *Switcher_get_input(Switcher *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input.object);
}

static int Switcher_set_input(Switcher *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a connection.");
        return -1;
    }

    PyObject *result = Switcher_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Switcher_apply_voice(void *object, double value, const asig_stream *source)
{
    Switcher *self = object;
    pan_error(asig_switcher_set_voice(&self->dsp, value, source));
}

static PyObject *Switcher_setVoice(Switcher *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->voice, Switcher_apply_voice, self, self->dsp.base.bufsize);
}

static PyObject *Switcher_get_voice(Switcher *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->voice, self->dsp.voice);
}

static int Switcher_set_voice(Switcher *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a connection.");
        return -1;
    }

    PyObject *result = Switcher_setVoice(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Switcher_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *voice = NULL;
    int outputs = 2;
    /* Preserve the public argument order and names. */
    static char *keywords[] = {"input", "outs", "voice", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|iO", keywords, &input, &outputs, &voice))
    {
        return NULL;
    }

    Switcher *self = (Switcher *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input.stream = Asig_GetStream(input, asig_server_get_buffer_size(server));
    if (!self->input.stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input.object = Py_NewRef(input);
    asig_status status = asig_switcher_init_from_server(&self->dsp, server, self->input.stream->core, outputs, NULL);
    if (pan_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Switcher_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (voice)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setVoice", voice);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for Switcher. */
static PyGetSetDef Switcher_getset[] = {
    {"input", (getter)Switcher_get_input, (setter)Switcher_set_input, NULL, NULL},
    {"voice", (getter)Switcher_get_voice, (setter)Switcher_set_voice, NULL, NULL},
    {NULL}
};

/* Immutable binding identities. */
static PyMemberDef Switcher_members[] = {
    {"server", T_OBJECT_EX, offsetof(Switcher, server), READONLY, "server."},
    {"stream", T_OBJECT_EX, offsetof(Switcher, stream), READONLY, "stream."},
    {NULL}
};

/* Public scheduling, connection and arithmetic methods. */
static PyMethodDef Switcher_methods[] = {
    {"getServer", (PyCFunction)Switcher_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Switcher_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Switcher_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Switcher_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setInput", (PyCFunction)Switcher_setInput, METH_O, "setInput."},
    {"setVoice", (PyCFunction)Switcher_setVoice, METH_O, "setVoice."},
    {NULL}
};

/* Python heap type lifecycle. */
static PyType_Slot SwitcherType_slots[] = {
    {Py_tp_dealloc, Switcher_dealloc},
    {Py_tp_traverse, Switcher_traverse},
    {Py_tp_clear, Switcher_clear},
    {Py_tp_getset, Switcher_getset},
    {Py_tp_members, Switcher_members},
    {Py_tp_methods, Switcher_methods},
    {Py_tp_new, Switcher_new},
    {0, NULL}
};

/* Public base type name and size. */
static PyType_Spec SwitcherType_spec = {
    "_pyo.Switcher_base", sizeof(Switcher), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, SwitcherType_slots
};

PyTypeObject *PyoCreateSwitcherType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SwitcherType_spec, NULL);
}

/* Python ownership and concrete native Switch state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_switch dsp;
} Switch;

static void Switch_compute(Switch *self)
{
    asig_switch_process(&self->dsp);
}

static int Switch_traverse(Switch *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->producer);

    return 0;
}

static int Switch_clear(Switch *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_switch_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->producer);
    Py_CLEAR(self->server);

    return 0;
}

static void Switch_dealloc(Switch *self)
{
    pyo_GC_UNTRACK(self);
    Switch_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Switch_getServer(Switch *self)
{
    GET_SERVER
}

static PyObject *Switch_getStream(Switch *self)
{
    GET_STREAM
}

static PyObject *Switch_play(Switch *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 0);
}

static PyObject *Switch_stop(Switch *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.output.base, args, kwds);
}

static PyObject *Switch_setMul(Switch *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *Switch_setAdd(Switch *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *Switch_setDiv(Switch *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *Switch_setSub(Switch *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *Switch_multiply(Switch *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Switch_add(Switch *self, PyObject *arg)
{
    ADD
}

static PyObject *Switch_sub(Switch *self, PyObject *arg)
{
    SUB
}

static PyObject *Switch_div(Switch *self, PyObject *arg)
{
    DIV
}

static PyObject *Switch_inplace_multiply(Switch *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Switch_inplace_add(Switch *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Switch_inplace_sub(Switch *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Switch_inplace_div(Switch *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Switch_get_mul(Switch *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.output.base.mul);
}

static int Switch_set_mul(Switch *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Switch_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Switch_get_add(Switch *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.output.base.add);
}

static int Switch_set_add(Switch *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Switch_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Switch_out(Switch *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 1);
}

static PyObject *Switch_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer, *mul = NULL, *add = NULL;
    int channel;
    /* Preserve the public component constructor keywords. */
    static char *keywords[] = {"mainSplitter", "chnl", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "Oi|OO", keywords, &producer, &channel, &mul, &add))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_SWITCHER)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a Switcher producer.");
        return NULL;
    }

    Switcher *owner = (Switcher *)producer;
    Switch *self = (Switch *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    self->producer = Py_NewRef(producer);
    INIT_OBJECT_COMMON_DSP
    if (pan_error(asig_switch_init(&self->dsp, &owner->dsp, (size_t)channel, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Switch_compute));
    Stream_bindCore(self->stream, &self->dsp.output.base.stream);
    if (mul)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMul", mul);
    }

    if (add)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAdd", add);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for Switch. */
static PyGetSetDef Switch_getset[] = {
    {"mul", (getter)Switch_get_mul, (setter)Switch_set_mul, NULL, NULL},
    {"add", (getter)Switch_get_add, (setter)Switch_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities. */
static PyMemberDef Switch_members[] = {
    {"server", T_OBJECT_EX, offsetof(Switch, server), READONLY, "server."},
    {"stream", T_OBJECT_EX, offsetof(Switch, stream), READONLY, "stream."},
    {NULL}
};

/* Public scheduling, connection and arithmetic methods. */
static PyMethodDef Switch_methods[] = {
    {"getServer", (PyCFunction)Switch_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Switch_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Switch_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Switch_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Switch_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Switch_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Switch_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)Switch_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)Switch_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Python heap type lifecycle. */
static PyType_Slot SwitchType_slots[] = {
    {Py_tp_dealloc, Switch_dealloc},
    {Py_tp_traverse, Switch_traverse},
    {Py_tp_clear, Switch_clear},
    {Py_tp_getset, Switch_getset},
    {Py_tp_members, Switch_members},
    {Py_tp_methods, Switch_methods},
    {Py_tp_new, Switch_new},
    {Py_nb_multiply, Switch_multiply},
    {Py_nb_add, Switch_add},
    {Py_nb_subtract, Switch_sub},
    {Py_nb_true_divide, Switch_div},
    {Py_nb_inplace_multiply, Switch_inplace_multiply},
    {Py_nb_inplace_add, Switch_inplace_add},
    {Py_nb_inplace_subtract, Switch_inplace_sub},
    {Py_nb_inplace_true_divide, Switch_inplace_div},
    {0, NULL}
};

/* Public base type name and size. */
static PyType_Spec SwitchType_spec = {
    "_pyo.Switch_base", sizeof(Switch), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, SwitchType_slots
};

PyTypeObject *PyoCreateSwitchType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SwitchType_spec, NULL);
}

/* Python ownership and concrete native VoiceManager state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    PyObject *sources;
    PyObject *source_owners;
    PyObject *source_streams;
    asig_voice_manager dsp;
} VoiceManager;

static void VoiceManager_compute(VoiceManager *self)
{
    asig_voice_manager_process(&self->dsp);
}

static int VoiceManager_traverse(VoiceManager *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->sources);
    Py_VISIT(self->source_owners);
    Py_VISIT(self->source_streams);

    return 0;
}

static int VoiceManager_clear(VoiceManager *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_voice_manager_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->sources);
    Py_CLEAR(self->source_owners);
    Py_CLEAR(self->source_streams);
    Py_CLEAR(self->server);

    return 0;
}

static void VoiceManager_dealloc(VoiceManager *self)
{
    pyo_GC_UNTRACK(self);
    VoiceManager_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *VoiceManager_getServer(VoiceManager *self)
{
    GET_SERVER
}

static PyObject *VoiceManager_getStream(VoiceManager *self)
{
    GET_STREAM
}

static PyObject *VoiceManager_play(VoiceManager *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *VoiceManager_stop(VoiceManager *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *VoiceManager_setMul(VoiceManager *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *VoiceManager_setAdd(VoiceManager *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *VoiceManager_setDiv(VoiceManager *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *VoiceManager_setSub(VoiceManager *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *VoiceManager_multiply(VoiceManager *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *VoiceManager_add(VoiceManager *self, PyObject *arg)
{
    ADD
}

static PyObject *VoiceManager_sub(VoiceManager *self, PyObject *arg)
{
    SUB
}

static PyObject *VoiceManager_div(VoiceManager *self, PyObject *arg)
{
    DIV
}

static PyObject *VoiceManager_inplace_multiply(VoiceManager *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *VoiceManager_inplace_add(VoiceManager *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *VoiceManager_inplace_sub(VoiceManager *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *VoiceManager_inplace_div(VoiceManager *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *VoiceManager_get_mul(VoiceManager *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int VoiceManager_set_mul(VoiceManager *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = VoiceManager_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *VoiceManager_get_add(VoiceManager *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int VoiceManager_set_add(VoiceManager *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = VoiceManager_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *VoiceManager_out(VoiceManager *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *VoiceManager_setInput(VoiceManager *self, PyObject *arg)
{
    Stream *stream = Asig_GetStream(arg, self->dsp.base.bufsize);
    if (!stream)
    {
        return NULL;
    }

    if (pan_error(asig_voice_manager_set_input(&self->dsp, stream->core)) < 0)
    {
        Py_DECREF(stream);
        return NULL;
    }

    AsigParameter previous = self->input;
    self->input.object = Py_NewRef(arg);
    self->input.stream = stream;
    Asig_ClearParameter(&previous);
    Py_RETURN_NONE;
}

static PyObject *VoiceManager_get_input(VoiceManager *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input.object);
}

static int VoiceManager_set_input(VoiceManager *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a connection.");
        return -1;
    }

    PyObject *result = VoiceManager_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *VoiceManager_setTriggers(VoiceManager *self, PyObject *arg)
{
    PyObject *owners = NULL, *streams = NULL;
    const asig_stream **descriptors = NULL;
    if (pan_prepare_inputs(arg, self->dsp.base.bufsize, &owners, &streams, &descriptors) < 0)
    {
        return NULL;
    }

    asig_status status = asig_voice_manager_set_sources(&self->dsp, descriptors, (size_t)PyTuple_GET_SIZE(owners));
    PyMem_Free(descriptors);
    if (pan_error(status) < 0)
    {
        Py_DECREF(owners);
        Py_DECREF(streams);
        return NULL;
    }

    PyObject *old_sources = self->sources, *old_owners = self->source_owners, *old_streams = self->source_streams;
    self->sources = Py_NewRef(arg);
    self->source_owners = owners;
    self->source_streams = streams;
    Py_XDECREF(old_sources);
    Py_XDECREF(old_owners);
    Py_XDECREF(old_streams);
    Py_RETURN_NONE;
}

static PyObject *VoiceManager_get_triggers(VoiceManager *self, void *closure)
{
    (void)closure;

    return self->sources ? Py_NewRef(self->sources) : PyList_New(0);
}

static int VoiceManager_set_triggers(VoiceManager *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete source lists.");
        return -1;
    }

    PyObject *result = VoiceManager_setTriggers(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *VoiceManager_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *triggers = NULL, *mul = NULL, *add = NULL;
    /* Preserve the public argument order and names. */
    static char *keywords[] = {"input", "triggers", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OOO", keywords, &input, &triggers, &mul, &add))
    {
        return NULL;
    }

    VoiceManager *self = (VoiceManager *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input.stream = Asig_GetStream(input, asig_server_get_buffer_size(server));
    if (!self->input.stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input.object = Py_NewRef(input);
    asig_status status = asig_voice_manager_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        NULL,
        0,
        NULL
    );
    if (pan_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(VoiceManager_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (triggers && triggers != Py_None)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setTriggers", triggers);
    }

    if (mul)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMul", mul);
    }

    if (add)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAdd", add);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for VoiceManager. */
static PyGetSetDef VoiceManager_getset[] = {
    {"mul", (getter)VoiceManager_get_mul, (setter)VoiceManager_set_mul, NULL, NULL},
    {"add", (getter)VoiceManager_get_add, (setter)VoiceManager_set_add, NULL, NULL},
    {"input", (getter)VoiceManager_get_input, (setter)VoiceManager_set_input, NULL, NULL},
    {"triggers", (getter)VoiceManager_get_triggers, (setter)VoiceManager_set_triggers, "Reassign or call setTriggers after list edits.", NULL},
    {NULL}
};

/* Immutable binding identities. */
static PyMemberDef VoiceManager_members[] = {
    {"server", T_OBJECT_EX, offsetof(VoiceManager, server), READONLY, "server."},
    {"stream", T_OBJECT_EX, offsetof(VoiceManager, stream), READONLY, "stream."},
    {NULL}
};

/* Public scheduling, connection and arithmetic methods. */
static PyMethodDef VoiceManager_methods[] = {
    {"getServer", (PyCFunction)VoiceManager_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)VoiceManager_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)VoiceManager_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)VoiceManager_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)VoiceManager_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)VoiceManager_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)VoiceManager_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)VoiceManager_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)VoiceManager_setDiv, METH_O, "setDiv."},
    {"setInput", (PyCFunction)VoiceManager_setInput, METH_O, "setInput."},
    {"setTriggers", (PyCFunction)VoiceManager_setTriggers, METH_O, "setTriggers."},
    {NULL}
};

/* Python heap type lifecycle. */
static PyType_Slot VoiceManagerType_slots[] = {
    {Py_tp_dealloc, VoiceManager_dealloc},
    {Py_tp_traverse, VoiceManager_traverse},
    {Py_tp_clear, VoiceManager_clear},
    {Py_tp_getset, VoiceManager_getset},
    {Py_tp_members, VoiceManager_members},
    {Py_tp_methods, VoiceManager_methods},
    {Py_tp_new, VoiceManager_new},
    {Py_nb_multiply, VoiceManager_multiply},
    {Py_nb_add, VoiceManager_add},
    {Py_nb_subtract, VoiceManager_sub},
    {Py_nb_true_divide, VoiceManager_div},
    {Py_nb_inplace_multiply, VoiceManager_inplace_multiply},
    {Py_nb_inplace_add, VoiceManager_inplace_add},
    {Py_nb_inplace_subtract, VoiceManager_inplace_sub},
    {Py_nb_inplace_true_divide, VoiceManager_inplace_div},
    {0, NULL}
};

/* Public base type name and size. */
static PyType_Spec VoiceManagerType_spec = {
    "_pyo.VoiceManager_base", sizeof(VoiceManager), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, VoiceManagerType_slots
};

PyTypeObject *PyoCreateVoiceManagerType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &VoiceManagerType_spec, NULL);
}

/* Python ownership and concrete native Mixer state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PyObject *routes;
    uint64_t next_key;
    int editing;
    asig_mixer dsp;
} Mixer;

static void Mixer_compute(Mixer *self)
{
    asig_mixer_process(&self->dsp);
}

static int Mixer_traverse(Mixer *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->routes);

    return 0;
}

static int Mixer_clear(Mixer *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_mixer_destroy(&self->dsp);
    Py_CLEAR(self->routes);
    Py_CLEAR(self->server);

    return 0;
}

static void Mixer_dealloc(Mixer *self)
{
    pyo_GC_UNTRACK(self);
    Mixer_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Mixer_getServer(Mixer *self)
{
    GET_SERVER
}

static PyObject *Mixer_getStream(Mixer *self)
{
    GET_STREAM
}

static PyObject *Mixer_play(Mixer *self, PyObject *args, PyObject *kwds)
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

static PyObject *Mixer_stop(Mixer *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *Mixer_setTime_impl(Mixer *self, PyObject *arg)
{
    double time = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || pan_error(asig_mixer_set_time(&self->dsp, time)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Mixer_addInput_impl(Mixer *self, PyObject *args, PyObject *kwds)
{
    PyObject *voice, *input;
    /* Mixer keys are arbitrary hashable Python objects. */
    static char *keywords[] = {"voice", "input", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OO", keywords, &voice, &input))
    {
        return NULL;
    }

    PyObject *previous = PyDict_GetItemWithError(self->routes, voice);
    if (!previous && PyErr_Occurred())
    {
        return NULL;
    }

    uint64_t key = previous ? PyLong_AsUnsignedLongLong(PyTuple_GET_ITEM(previous, 0)) : self->next_key;
    if (!previous && key == UINT64_MAX)
    {
        PyErr_SetString(PyExc_OverflowError, "Mixer identity space exhausted.");
        return NULL;
    }

    Stream *stream = Asig_GetStream(input, self->dsp.base.bufsize);
    if (!stream)
    {
        return NULL;
    }

    PyObject *identity = PyLong_FromUnsignedLongLong(key);
    PyObject *entry = identity ? PyTuple_Pack(3, identity, input, (PyObject *)stream) : NULL;
    Py_XDECREF(identity);
    Py_DECREF(stream);
    if (!entry)
    {
        return NULL;
    }

    /* Prepare the dictionary before native commit so Python allocation failures cannot split state. */
    PyObject *replacement = PyDict_Copy(self->routes);
    if (!replacement || PyDict_SetItem(replacement, voice, entry) < 0)
    {
        Py_XDECREF(replacement);
        Py_DECREF(entry);
        return NULL;
    }

    if (pan_error(asig_mixer_set_input(&self->dsp, key, stream->core)) < 0)
    {
        Py_DECREF(replacement);
        Py_DECREF(entry);
        return NULL;
    }

    PyObject *old_routes = self->routes;
    self->routes = replacement;
    if (!previous)
    {
        self->next_key++;
    }

    Py_DECREF(old_routes);
    Py_DECREF(entry);
    Py_RETURN_NONE;
}

static PyObject *Mixer_delInput_impl(Mixer *self, PyObject *arg)
{
    PyObject *entry = PyDict_GetItemWithError(self->routes, arg);
    if (!entry)
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetObject(PyExc_KeyError, arg);
        }

        return NULL;
    }

    uint64_t key = PyLong_AsUnsignedLongLong(PyTuple_GET_ITEM(entry, 0));
    PyObject *replacement = PyDict_Copy(self->routes);
    if (!replacement || PyDict_DelItem(replacement, arg) < 0)
    {
        Py_XDECREF(replacement);
        return NULL;
    }

    if (pan_error(asig_mixer_remove_input(&self->dsp, key)) < 0)
    {
        Py_DECREF(replacement);
        return NULL;
    }

    PyObject *previous = self->routes;
    self->routes = replacement;
    Py_DECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *Mixer_setAmp_impl(Mixer *self, PyObject *args, PyObject *kwds)
{
    PyObject *voice;
    int channel;
    double amplitude;
    /* Native gains are authoritative; lookup translates only the Python key. */
    static char *keywords[] = {"vin", "vout", "amp", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "Oid", keywords, &voice, &channel, &amplitude))
    {
        return NULL;
    }

    PyObject *entry = PyDict_GetItemWithError(self->routes, voice);
    if (!entry)
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetObject(PyExc_KeyError, voice);
        }

        return NULL;
    }

    uint64_t key = PyLong_AsUnsignedLongLong(PyTuple_GET_ITEM(entry, 0));
    if (pan_error(asig_mixer_set_amp(&self->dsp, key, (size_t)channel, amplitude)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Reject control reentry while host conversions or key hashing prepare a route edit. */
static PyObject *Mixer_setTime(Mixer *self, PyObject *arg)
{
    if (self->editing)
    {
        PyErr_SetString(PyExc_RuntimeError, "Recursive mixer configuration is not supported.");
        return NULL;
    }

    self->editing = 1;
    PyObject *result = Mixer_setTime_impl(self, arg);
    self->editing = 0;

    return result;
}

/* Reject control reentry while host conversions or key hashing prepare a route edit. */
static PyObject *Mixer_addInput(Mixer *self, PyObject *args, PyObject *kwds)
{
    if (self->editing)
    {
        PyErr_SetString(PyExc_RuntimeError, "Recursive mixer configuration is not supported.");
        return NULL;
    }

    self->editing = 1;
    PyObject *result = Mixer_addInput_impl(self, args, kwds);
    self->editing = 0;

    return result;
}

/* Reject control reentry while host conversions or key hashing prepare a route edit. */
static PyObject *Mixer_delInput(Mixer *self, PyObject *arg)
{
    if (self->editing)
    {
        PyErr_SetString(PyExc_RuntimeError, "Recursive mixer configuration is not supported.");
        return NULL;
    }

    self->editing = 1;
    PyObject *result = Mixer_delInput_impl(self, arg);
    self->editing = 0;

    return result;
}

/* Reject control reentry while host conversions or key hashing prepare a route edit. */
static PyObject *Mixer_setAmp(Mixer *self, PyObject *args, PyObject *kwds)
{
    if (self->editing)
    {
        PyErr_SetString(PyExc_RuntimeError, "Recursive mixer configuration is not supported.");
        return NULL;
    }

    self->editing = 1;
    PyObject *result = Mixer_setAmp_impl(self, args, kwds);
    self->editing = 0;

    return result;
}

static PyObject *Mixer_get_inputs_impl(Mixer *self, void *closure)
{
    (void)closure;
    PyObject *result = PyDict_New();
    if (!result)
    {
        return NULL;
    }

    PyObject *routes = Py_NewRef(self->routes);
    Py_ssize_t position = 0;
    PyObject *key, *entry;
    while (PyDict_Next(routes, &position, &key, &entry))
    {
        if (PyDict_SetItem(result, key, PyTuple_GET_ITEM(entry, 1)) < 0)
        {
            Py_DECREF(routes);
            Py_DECREF(result);
            return NULL;
        }
    }

    Py_DECREF(routes);

    return result;
}

static PyObject *Mixer_get_gains_impl(Mixer *self, void *closure)
{
    (void)closure;
    PyObject *result = PyDict_New();
    if (!result)
    {
        return NULL;
    }

    PyObject *routes = Py_NewRef(self->routes);
    Py_ssize_t position = 0;
    PyObject *key, *entry;
    while (PyDict_Next(routes, &position, &key, &entry))
    {
        uint64_t identity = PyLong_AsUnsignedLongLong(PyTuple_GET_ITEM(entry, 0));
        PyObject *values = PyList_New((Py_ssize_t)self->dsp.base.output_count);
        if (!values)
        {
            Py_DECREF(routes);
            Py_DECREF(result);
            return NULL;
        }

        for (size_t channel = 0; channel < self->dsp.base.output_count; channel++)
        {
            double value;
            asig_mixer_get_amp(&self->dsp, identity, channel, &value);
            PyObject *number = PyFloat_FromDouble(value);
            if (!number)
            {
                Py_DECREF(values);
                Py_DECREF(routes);
                Py_DECREF(result);
                return NULL;
            }

            PyList_SET_ITEM(values, (Py_ssize_t)channel, number);
        }

        int status = PyDict_SetItem(result, key, values);
        Py_DECREF(values);
        if (status < 0)
        {
            Py_DECREF(routes);
            Py_DECREF(result);
            return NULL;
        }
    }

    Py_DECREF(routes);

    return result;
}

/* Hold route state stable while snapshot dictionary keys invoke host hashing. */
static PyObject *Mixer_get_inputs(Mixer *self, void *closure)
{
    int previous_editing = self->editing;
    self->editing = 1;
    PyObject *result = Mixer_get_inputs_impl(self, closure);
    self->editing = previous_editing;

    return result;
}

/* Hold route state stable while snapshot dictionary keys invoke host hashing. */
static PyObject *Mixer_get_gains(Mixer *self, void *closure)
{
    int previous_editing = self->editing;
    self->editing = 1;
    PyObject *result = Mixer_get_gains_impl(self, closure);
    self->editing = previous_editing;

    return result;
}

static PyObject *Mixer_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    int outputs = 2;
    double time = .025;
    /* Preserve the public argument order and names. */
    static char *keywords[] = {"outs", "time", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "|id", keywords, &outputs, &time))
    {
        return NULL;
    }

    Mixer *self = (Mixer *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->routes = PyDict_New();
    if (!self->routes)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_status status = asig_mixer_init_from_server(&self->dsp, server, outputs, time, NULL);
    if (pan_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Mixer_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for Mixer. */
static PyGetSetDef Mixer_getset[] = {
    {"inputs", (getter)Mixer_get_inputs, NULL, "Input snapshot; use addInput/delInput to edit routes.", NULL},
    {"gains", (getter)Mixer_get_gains, NULL, "Target gain snapshot; use setAmp to change gains.", NULL},
    {NULL}
};

/* Immutable binding identities. */
static PyMemberDef Mixer_members[] = {
    {"server", T_OBJECT_EX, offsetof(Mixer, server), READONLY, "server."},
    {"stream", T_OBJECT_EX, offsetof(Mixer, stream), READONLY, "stream."},
    {NULL}
};

/* Public scheduling, connection and arithmetic methods. */
static PyMethodDef Mixer_methods[] = {
    {"getServer", (PyCFunction)Mixer_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Mixer_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Mixer_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Mixer_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setTime", (PyCFunction)Mixer_setTime, METH_O, "setTime."},
    {"addInput", (PyCFunction)Mixer_addInput, METH_VARARGS | METH_KEYWORDS, "addInput."},
    {"delInput", (PyCFunction)Mixer_delInput, METH_O, "delInput."},
    {"setAmp", (PyCFunction)Mixer_setAmp, METH_VARARGS | METH_KEYWORDS, "setAmp."},
    {NULL}
};

/* Python heap type lifecycle. */
static PyType_Slot MixerType_slots[] = {
    {Py_tp_dealloc, Mixer_dealloc},
    {Py_tp_traverse, Mixer_traverse},
    {Py_tp_clear, Mixer_clear},
    {Py_tp_getset, Mixer_getset},
    {Py_tp_members, Mixer_members},
    {Py_tp_methods, Mixer_methods},
    {Py_tp_new, Mixer_new},
    {0, NULL}
};

/* Public base type name and size. */
static PyType_Spec MixerType_spec = {
    "_pyo.Mixer_base", sizeof(Mixer), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, MixerType_slots
};

PyTypeObject *PyoCreateMixerType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MixerType_spec, NULL);
}

/* Python ownership and concrete native MixerVoice state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_mixer_voice dsp;
} MixerVoice;

static void MixerVoice_compute(MixerVoice *self)
{
    asig_mixer_voice_process(&self->dsp);
}

static int MixerVoice_traverse(MixerVoice *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->producer);

    return 0;
}

static int MixerVoice_clear(MixerVoice *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_mixer_voice_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->producer);
    Py_CLEAR(self->server);

    return 0;
}

static void MixerVoice_dealloc(MixerVoice *self)
{
    pyo_GC_UNTRACK(self);
    MixerVoice_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *MixerVoice_getServer(MixerVoice *self)
{
    GET_SERVER
}

static PyObject *MixerVoice_getStream(MixerVoice *self)
{
    GET_STREAM
}

static PyObject *MixerVoice_play(MixerVoice *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 0);
}

static PyObject *MixerVoice_stop(MixerVoice *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.output.base, args, kwds);
}

static PyObject *MixerVoice_setMul(MixerVoice *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *MixerVoice_setAdd(MixerVoice *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *MixerVoice_setDiv(MixerVoice *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *MixerVoice_setSub(MixerVoice *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *MixerVoice_multiply(MixerVoice *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *MixerVoice_add(MixerVoice *self, PyObject *arg)
{
    ADD
}

static PyObject *MixerVoice_sub(MixerVoice *self, PyObject *arg)
{
    SUB
}

static PyObject *MixerVoice_div(MixerVoice *self, PyObject *arg)
{
    DIV
}

static PyObject *MixerVoice_inplace_multiply(MixerVoice *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *MixerVoice_inplace_add(MixerVoice *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *MixerVoice_inplace_sub(MixerVoice *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *MixerVoice_inplace_div(MixerVoice *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *MixerVoice_get_mul(MixerVoice *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.output.base.mul);
}

static int MixerVoice_set_mul(MixerVoice *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MixerVoice_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MixerVoice_get_add(MixerVoice *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.output.base.add);
}

static int MixerVoice_set_add(MixerVoice *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MixerVoice_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MixerVoice_out(MixerVoice *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 1);
}

static PyObject *MixerVoice_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer, *mul = NULL, *add = NULL;
    int channel;
    /* Preserve the public component constructor keywords. */
    static char *keywords[] = {"mainMixer", "chnl", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "Oi|OO", keywords, &producer, &channel, &mul, &add))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_MIXER)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a Mixer producer.");
        return NULL;
    }

    Mixer *owner = (Mixer *)producer;
    MixerVoice *self = (MixerVoice *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    self->producer = Py_NewRef(producer);
    INIT_OBJECT_COMMON_DSP
    if (pan_error(asig_mixer_voice_init(&self->dsp, &owner->dsp, (size_t)channel, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MixerVoice_compute));
    Stream_bindCore(self->stream, &self->dsp.output.base.stream);
    if (mul)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMul", mul);
    }

    if (add)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAdd", add);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for MixerVoice. */
static PyGetSetDef MixerVoice_getset[] = {
    {"mul", (getter)MixerVoice_get_mul, (setter)MixerVoice_set_mul, NULL, NULL},
    {"add", (getter)MixerVoice_get_add, (setter)MixerVoice_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities. */
static PyMemberDef MixerVoice_members[] = {
    {"server", T_OBJECT_EX, offsetof(MixerVoice, server), READONLY, "server."},
    {"stream", T_OBJECT_EX, offsetof(MixerVoice, stream), READONLY, "stream."},
    {NULL}
};

/* Public scheduling, connection and arithmetic methods. */
static PyMethodDef MixerVoice_methods[] = {
    {"getServer", (PyCFunction)MixerVoice_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)MixerVoice_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)MixerVoice_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)MixerVoice_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)MixerVoice_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)MixerVoice_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)MixerVoice_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)MixerVoice_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)MixerVoice_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Python heap type lifecycle. */
static PyType_Slot MixerVoiceType_slots[] = {
    {Py_tp_dealloc, MixerVoice_dealloc},
    {Py_tp_traverse, MixerVoice_traverse},
    {Py_tp_clear, MixerVoice_clear},
    {Py_tp_getset, MixerVoice_getset},
    {Py_tp_members, MixerVoice_members},
    {Py_tp_methods, MixerVoice_methods},
    {Py_tp_new, MixerVoice_new},
    {Py_nb_multiply, MixerVoice_multiply},
    {Py_nb_add, MixerVoice_add},
    {Py_nb_subtract, MixerVoice_sub},
    {Py_nb_true_divide, MixerVoice_div},
    {Py_nb_inplace_multiply, MixerVoice_inplace_multiply},
    {Py_nb_inplace_add, MixerVoice_inplace_add},
    {Py_nb_inplace_subtract, MixerVoice_inplace_sub},
    {Py_nb_inplace_true_divide, MixerVoice_inplace_div},
    {0, NULL}
};

/* Public base type name and size. */
static PyType_Spec MixerVoiceType_spec = {
    "_pyo.MixerVoice_base", sizeof(MixerVoice), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, MixerVoiceType_slots
};

PyTypeObject *PyoCreateMixerVoiceType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MixerVoiceType_spec, NULL);
}

/* Python ownership and concrete native Selector state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter voice;
    PyObject *sources;
    PyObject *source_owners;
    PyObject *source_streams;
    asig_selector dsp;
} Selector;

static void Selector_compute(Selector *self)
{
    asig_selector_process(&self->dsp);
}

static int Selector_traverse(Selector *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->voice.object);
    Py_VISIT(self->voice.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->sources);
    Py_VISIT(self->source_owners);
    Py_VISIT(self->source_streams);

    return 0;
}

static int Selector_clear(Selector *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_selector_destroy(&self->dsp);
    Asig_ClearParameter(&self->voice);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->sources);
    Py_CLEAR(self->source_owners);
    Py_CLEAR(self->source_streams);
    Py_CLEAR(self->server);

    return 0;
}

static void Selector_dealloc(Selector *self)
{
    pyo_GC_UNTRACK(self);
    Selector_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Selector_getServer(Selector *self)
{
    GET_SERVER
}

static PyObject *Selector_getStream(Selector *self)
{
    GET_STREAM
}

static PyObject *Selector_play(Selector *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Selector_stop(Selector *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Selector_setMul(Selector *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Selector_setAdd(Selector *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Selector_setDiv(Selector *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Selector_setSub(Selector *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Selector_multiply(Selector *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Selector_add(Selector *self, PyObject *arg)
{
    ADD
}

static PyObject *Selector_sub(Selector *self, PyObject *arg)
{
    SUB
}

static PyObject *Selector_div(Selector *self, PyObject *arg)
{
    DIV
}

static PyObject *Selector_inplace_multiply(Selector *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Selector_inplace_add(Selector *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Selector_inplace_sub(Selector *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Selector_inplace_div(Selector *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Selector_get_mul(Selector *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Selector_set_mul(Selector *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Selector_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Selector_get_add(Selector *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Selector_set_add(Selector *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Selector_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Selector_out(Selector *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Selector_apply_voice(void *object, double value, const asig_stream *source)
{
    Selector *self = object;
    pan_error(asig_selector_set_voice(&self->dsp, value, source));
}

static PyObject *Selector_setVoice(Selector *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->voice, Selector_apply_voice, self, self->dsp.base.bufsize);
}

static PyObject *Selector_get_voice(Selector *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->voice, self->dsp.voice);
}

static int Selector_set_voice(Selector *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a connection.");
        return -1;
    }

    PyObject *result = Selector_setVoice(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Selector_setInputs(Selector *self, PyObject *arg)
{
    PyObject *owners = NULL, *streams = NULL;
    const asig_stream **descriptors = NULL;
    if (pan_prepare_inputs(arg, self->dsp.base.bufsize, &owners, &streams, &descriptors) < 0)
    {
        return NULL;
    }

    asig_status status = asig_selector_set_sources(&self->dsp, descriptors, (size_t)PyTuple_GET_SIZE(owners));
    PyMem_Free(descriptors);
    if (pan_error(status) < 0)
    {
        Py_DECREF(owners);
        Py_DECREF(streams);
        return NULL;
    }

    PyObject *old_sources = self->sources, *old_owners = self->source_owners, *old_streams = self->source_streams;
    self->sources = Py_NewRef(arg);
    self->source_owners = owners;
    self->source_streams = streams;
    Py_XDECREF(old_sources);
    Py_XDECREF(old_owners);
    Py_XDECREF(old_streams);
    Py_RETURN_NONE;
}

static PyObject *Selector_get_inputs(Selector *self, void *closure)
{
    (void)closure;

    return self->sources ? Py_NewRef(self->sources) : PyList_New(0);
}

static int Selector_set_inputs(Selector *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete source lists.");
        return -1;
    }

    PyObject *result = Selector_setInputs(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Selector_setMode(Selector *self, PyObject *arg)
{
    long mode = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (mode < INT_MIN || mode > INT_MAX)
    {
        PyErr_SetString(PyExc_OverflowError, "Mode outside int range.");
        return NULL;
    }

    asig_selector_set_mode(&self->dsp, (int)mode);
    Py_RETURN_NONE;
}

static PyObject *Selector_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *inputs, *voice = NULL, *mul = NULL, *add = NULL;
    /* Preserve the public argument order and names. */
    static char *keywords[] = {"inputs", "voice", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OOO", keywords, &inputs, &voice, &mul, &add))
    {
        return NULL;
    }

    Selector *self = (Selector *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    const asig_stream **descriptors = NULL;
    if (pan_prepare_inputs(
        inputs,
        asig_server_get_buffer_size(server),
        &self->source_owners,
        &self->source_streams,
        &descriptors
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->sources = Py_NewRef(inputs);
    asig_status status = asig_selector_init_from_server(
        &self->dsp,
        server,
        descriptors,
        (size_t)PyTuple_GET_SIZE(self->source_owners),
        NULL
    );
    PyMem_Free(descriptors);
    if (pan_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Selector_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (voice)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setVoice", voice);
    }

    if (mul)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMul", mul);
    }

    if (add)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAdd", add);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native properties for Selector. */
static PyGetSetDef Selector_getset[] = {
    {"mul", (getter)Selector_get_mul, (setter)Selector_set_mul, NULL, NULL},
    {"add", (getter)Selector_get_add, (setter)Selector_set_add, NULL, NULL},
    {"voice", (getter)Selector_get_voice, (setter)Selector_set_voice, NULL, NULL},
    {"inputs", (getter)Selector_get_inputs, (setter)Selector_set_inputs, "Reassign or call setInputs after list edits.", NULL},
    {NULL}
};

/* Immutable binding identities. */
static PyMemberDef Selector_members[] = {
    {"server", T_OBJECT_EX, offsetof(Selector, server), READONLY, "server."},
    {"stream", T_OBJECT_EX, offsetof(Selector, stream), READONLY, "stream."},
    {NULL}
};

/* Public scheduling, connection and arithmetic methods. */
static PyMethodDef Selector_methods[] = {
    {"getServer", (PyCFunction)Selector_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Selector_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Selector_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Selector_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Selector_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Selector_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Selector_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)Selector_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)Selector_setDiv, METH_O, "setDiv."},
    {"setVoice", (PyCFunction)Selector_setVoice, METH_O, "setVoice."},
    {"setInputs", (PyCFunction)Selector_setInputs, METH_O, "setInputs."},
    {"setMode", (PyCFunction)Selector_setMode, METH_O, "setMode."},
    {NULL}
};

/* Python heap type lifecycle. */
static PyType_Slot SelectorType_slots[] = {
    {Py_tp_dealloc, Selector_dealloc},
    {Py_tp_traverse, Selector_traverse},
    {Py_tp_clear, Selector_clear},
    {Py_tp_getset, Selector_getset},
    {Py_tp_members, Selector_members},
    {Py_tp_methods, Selector_methods},
    {Py_tp_new, Selector_new},
    {Py_nb_multiply, Selector_multiply},
    {Py_nb_add, Selector_add},
    {Py_nb_subtract, Selector_sub},
    {Py_nb_true_divide, Selector_div},
    {Py_nb_inplace_multiply, Selector_inplace_multiply},
    {Py_nb_inplace_add, Selector_inplace_add},
    {Py_nb_inplace_subtract, Selector_inplace_sub},
    {Py_nb_inplace_true_divide, Selector_inplace_div},
    {0, NULL}
};

/* Public base type name and size. */
static PyType_Spec SelectorType_spec = {
    "_pyo.Selector_base", sizeof(Selector), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, SelectorType_slots
};

PyTypeObject *PyoCreateSelectorType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SelectorType_spec, NULL);
}
