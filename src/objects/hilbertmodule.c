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
#include "servermodule.h"
#include "dummymodule.h"
#include "structmember.h"

static int hilbert_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid Hilbert configuration, component or stream connection.");
    }

    return -1;
}

/* Python input ownership and concrete native Hilbert producer state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter input;
    asig_hilbert dsp;
} HilbertMain;

static void HilbertMain_compute(HilbertMain *self)
{
    asig_hilbert_process(&self->dsp);
}

static int HilbertMain_traverse(HilbertMain *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);

    return 0;
}

static int HilbertMain_clear(HilbertMain *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_hilbert_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Py_CLEAR(self->server);

    return 0;
}

static void HilbertMain_dealloc(HilbertMain *self)
{
    pyo_GC_UNTRACK(self);
    HilbertMain_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *HilbertMain_play(HilbertMain *self, PyObject *args, PyObject *kwds)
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

static PyObject *HilbertMain_stop(HilbertMain *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *HilbertMain_getServer(HilbertMain *self)
{
    GET_SERVER
}

static PyObject *HilbertMain_getStream(HilbertMain *self)
{
    GET_STREAM
}

static int hilbert_input(AsigParameter *reference, PyObject *object, int frames)
{
    reference->stream = Asig_GetStream(object, frames);
    if (!reference->stream)
    {
        return -1;
    }

    reference->object = Py_NewRef(object);

    return 0;
}

static PyObject *HilbertMain_get_input(HilbertMain *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int HilbertMain_set_input(HilbertMain *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (hilbert_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (hilbert_error(asig_hilbert_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *HilbertMain_setInput(HilbertMain *self, PyObject *arg)
{
    if (HilbertMain_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *HilbertMain_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    /* Existing producer constructor keyword. */
    static char *keywords[] = {"input", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O", keywords, &input))
    {
        return NULL;
    }

    HilbertMain *self = (HilbertMain *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (hilbert_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    if (hilbert_error(asig_hilbert_init_from_server(&self->dsp, server, self->input.stream->core, NULL)) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(HilbertMain_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Native source connection exposed through checked ownership-aware accessors. */
static PyGetSetDef HilbertMain_getset[] = {
    {"input", (getter)HilbertMain_get_input, (setter)HilbertMain_set_input, NULL, NULL},
    {NULL}
};

/* Immutable Python server and stream identities. */
static PyMemberDef HilbertMain_members[] = {
    {"server", T_OBJECT_EX, offsetof(HilbertMain, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(HilbertMain, stream), READONLY, "Stream."},
    {NULL}
};

/* Producer scheduling and checked input methods. */
static PyMethodDef HilbertMain_methods[] = {
    {"getServer", (PyCFunction)HilbertMain_getServer, METH_NOARGS, "Return the server."},
    {"_getStream", (PyCFunction)HilbertMain_getStream, METH_NOARGS, "Return the producer stream."},
    {"play", (PyCFunction)HilbertMain_play, METH_VARARGS | METH_KEYWORDS, "Start processing."},
    {"stop", (PyCFunction)HilbertMain_stop, METH_VARARGS | METH_KEYWORDS, "Stop processing."},
    {"setInput", (PyCFunction)HilbertMain_setInput, METH_O, "Replace the retained input."},
    {NULL}
};

/* Python producer lifecycle, methods and constructor. */
static PyType_Slot HilbertMainType_slots[] = {
    {Py_tp_doc, "Hilbert producer with real and imaginary component streams."},
    {Py_tp_dealloc, HilbertMain_dealloc},
    {Py_tp_traverse, HilbertMain_traverse},
    {Py_tp_clear, HilbertMain_clear},
    {Py_tp_getset, HilbertMain_getset},
    {Py_tp_members, HilbertMain_members},
    {Py_tp_methods, HilbertMain_methods},
    {Py_tp_new, HilbertMain_new},
    {0, NULL}
};

/* Python producer type definition. */
static PyType_Spec HilbertMainType_spec = {
    "_pyo.HilbertMain_base", sizeof(HilbertMain), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, HilbertMainType_slots
};

PyTypeObject *PyoCreateHilbertMainType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &HilbertMainType_spec, NULL);
}

/* Independently scheduled component view retaining its native producer owner. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_output dsp;
} Hilbert;

static void Hilbert_compute(Hilbert *self)
{
    asig_output_process(&self->dsp);
}

static int Hilbert_traverse(Hilbert *self, visitproc visit, void *arg)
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

static int Hilbert_clear(Hilbert *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_output_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->producer);
    Py_CLEAR(self->server);

    return 0;
}

static void Hilbert_dealloc(Hilbert *self)
{
    pyo_GC_UNTRACK(self);
    Hilbert_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Hilbert_getServer(Hilbert *self)
{
    GET_SERVER
}

static PyObject *Hilbert_getStream(Hilbert *self)
{
    GET_STREAM
}

static PyObject *Hilbert_play(Hilbert *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Hilbert_stop(Hilbert *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Hilbert_setMul(Hilbert *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Hilbert_setAdd(Hilbert *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Hilbert_setDiv(Hilbert *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Hilbert_setSub(Hilbert *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Hilbert_multiply(Hilbert *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Hilbert_add(Hilbert *self, PyObject *arg)
{
    ADD
}

static PyObject *Hilbert_sub(Hilbert *self, PyObject *arg)
{
    SUB
}

static PyObject *Hilbert_div(Hilbert *self, PyObject *arg)
{
    DIV
}

static PyObject *Hilbert_inplace_multiply(Hilbert *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Hilbert_inplace_add(Hilbert *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Hilbert_inplace_sub(Hilbert *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Hilbert_inplace_div(Hilbert *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Hilbert_get_mul(Hilbert *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Hilbert_set_mul(Hilbert *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Hilbert_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Hilbert_get_add(Hilbert *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Hilbert_set_add(Hilbert *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Hilbert_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Hilbert_out(Hilbert *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Hilbert_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer, *mul = NULL, *add = NULL;
    int channel;
    /* Existing component-view constructor keyword order. */
    static char *keywords[] = {"mainSplitter", "chnl", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "Oi|OO", keywords, &producer, &channel, &mul, &add))
    {
        return NULL;
    }

    PyTypeObject *expected = PyoType_GetCurrent(PYO_RUNTIME_TYPE_HILBERTMAIN);
    if (!PyObject_TypeCheck(producer, expected))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a HilbertMain producer.");

        return NULL;
    }

    HilbertMain *owner = (HilbertMain *)producer;
    const asig_stream *source = asig_multi_output_get_output(&owner->dsp.base, (size_t)channel);
    if (!source)
    {
        PyErr_SetString(PyExc_ValueError, "Hilbert component must be 0 (real) or 1 (imaginary).");

        return NULL;
    }

    Hilbert *self = (Hilbert *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    self->producer = Py_NewRef(producer);
    INIT_OBJECT_COMMON_DSP
    if (hilbert_error(asig_output_init(
        &self->dsp,
        owner->dsp.base.sr,
        owner->dsp.base.bufsize,
        source,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Hilbert_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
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

/* Native-backed properties and immutable binding identities for Hilbert. */
static PyGetSetDef Hilbert_getset[] = {
    {"mul", (getter)Hilbert_get_mul, (setter)Hilbert_set_mul, NULL, NULL},
    {"add", (getter)Hilbert_get_add, (setter)Hilbert_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Hilbert. */
static PyMemberDef Hilbert_members[] = {
    {"server", T_OBJECT_EX, offsetof(Hilbert, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Hilbert, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Hilbert. */
static PyMethodDef Hilbert_methods[] = {
    {"getServer", (PyCFunction)Hilbert_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Hilbert_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Hilbert_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Hilbert_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Hilbert_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Hilbert_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Hilbert_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)Hilbert_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)Hilbert_setSub, METH_O, "setSub."},
    {NULL}
};

/* Python heap type slots for Hilbert. */
static PyType_Slot HilbertType_slots[] = {
    {Py_tp_dealloc, Hilbert_dealloc},
    {Py_tp_traverse, Hilbert_traverse},
    {Py_tp_clear, Hilbert_clear},
    {Py_tp_methods, Hilbert_methods},
    {Py_tp_members, Hilbert_members},
    {Py_tp_getset, Hilbert_getset},
    {Py_tp_new, Hilbert_new},
    {Py_nb_multiply, Hilbert_multiply},
    {Py_nb_add, Hilbert_add},
    {Py_nb_subtract, Hilbert_sub},
    {Py_nb_true_divide, Hilbert_div},
    {Py_nb_inplace_multiply, Hilbert_inplace_multiply},
    {Py_nb_inplace_add, Hilbert_inplace_add},
    {Py_nb_inplace_subtract, Hilbert_inplace_sub},
    {Py_nb_inplace_true_divide, Hilbert_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Hilbert. */
static PyType_Spec HilbertType_spec = {
    "_pyo.Hilbert_base", sizeof(Hilbert), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, HilbertType_slots
};

PyTypeObject *PyoCreateHilbertType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &HilbertType_spec, NULL);
}
