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

/* Python resource/arithmetic ownership and concrete native summing processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    PyObject *input_owners;
    PyObject *input_streams;
    asig_mix dsp;
} Mix;

/* Translate preparation errors before Python reference state is committed. */
static int mix_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid Mix configuration or input connection.");
    }

    return -1;
}

/* Snapshot providers and resolve retained live streams entirely outside rendering. */
static int mix_prepare_inputs(
    PyObject *input,
    int frames,
    PyObject **owners,
    PyObject **streams,
    const asig_stream ***descriptors
)
{
    if (!PyList_Check(input))
    {
        PyErr_SetString(PyExc_TypeError, "Mix input must be a list of audio providers.");

        return -1;
    }

    Py_ssize_t count = PyList_GET_SIZE(input);
    if (count > INT_MAX || (size_t)count > SIZE_MAX / sizeof(asig_stream *))
    {
        PyErr_SetString(PyExc_ValueError, "Too many Mix inputs.");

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

static void Mix_compute_next_data_frame(Mix *self)
{
    asig_mix_process(&self->dsp);
}

static int Mix_traverse(Mix *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_owners);
    Py_VISIT(self->input_streams);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Mix_clear(Mix *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_mix_destroy(&self->dsp);
    Py_CLEAR(self->input);
    Py_CLEAR(self->input_owners);
    Py_CLEAR(self->input_streams);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Mix_dealloc(Mix *self)
{
    pyo_GC_UNTRACK(self);
    Mix_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Mix_setInput(Mix *self, PyObject *arg)
{
    PyObject *owners = NULL, *streams = NULL;
    const asig_stream **descriptors = NULL;
    if (mix_prepare_inputs(arg, self->dsp.base.bufsize, &owners, &streams, &descriptors) < 0)
    {
        return NULL;
    }

    asig_status status = asig_mix_set_inputs(&self->dsp, descriptors, (size_t)PyTuple_GET_SIZE(owners));
    PyMem_Free(descriptors);
    if (mix_error(status) < 0)
    {
        Py_DECREF(owners);
        Py_DECREF(streams);

        return NULL;
    }

    PyObject *previous_input = self->input;
    PyObject *previous_owners = self->input_owners;
    PyObject *previous_streams = self->input_streams;
    self->input = Py_NewRef(arg);
    self->input_owners = owners;
    self->input_streams = streams;
    Py_XDECREF(previous_streams);
    Py_XDECREF(previous_owners);
    Py_XDECREF(previous_input);
    Py_RETURN_NONE;
}

static PyObject *Mix_get_input(Mix *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input);
}

static int Mix_set_input(Mix *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete Mix input connections.");

        return -1;
    }

    PyObject *result = Mix_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Mix_getServer(Mix *self)
{
    GET_SERVER
}

static PyObject *Mix_getStream(Mix *self)
{
    GET_STREAM
}

static PyObject *Mix_play(Mix *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Mix_out(Mix *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Mix_stop(Mix *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Mix_setMul(Mix *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Mix_setAdd(Mix *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Mix_setDiv(Mix *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Mix_setSub(Mix *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Mix_multiply(Mix *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Mix_add(Mix *self, PyObject *arg)
{
    ADD
}

static PyObject *Mix_sub(Mix *self, PyObject *arg)
{
    SUB
}

static PyObject *Mix_div(Mix *self, PyObject *arg)
{
    DIV
}

static PyObject *Mix_inplace_multiply(Mix *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Mix_inplace_add(Mix *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Mix_inplace_sub(Mix *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Mix_inplace_div(Mix *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Mix_get_mul(Mix *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Mix_set_mul(Mix *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Mix_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Mix_get_add(Mix *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Mix_set_add(Mix *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Mix_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Mix_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OO", keywords, &input, &mul, &add))
    {
        return NULL;
    }

    Mix *self = (Mix *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    const asig_stream **descriptors = NULL;
    if (mix_prepare_inputs(
        input,
        asig_server_get_buffer_size(server),
        &self->input_owners,
        &self->input_streams,
        &descriptors
    ) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_mix_init_from_server(
        &self->dsp,
        server,
        descriptors,
        (size_t)PyTuple_GET_SIZE(self->input_owners),
        NULL
    );
    PyMem_Free(descriptors);
    if (mix_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Mix_compute_next_data_frame));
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

/* Prepared membership and native-backed arithmetic properties. */
static PyGetSetDef Mix_getset[] = {
    {"input", (getter)Mix_get_input, (setter)Mix_set_input, "Prepared input list; reassign after editing.", NULL},
    {"mul", (getter)Mix_get_mul, (setter)Mix_set_mul, NULL, NULL},
    {"add", (getter)Mix_get_add, (setter)Mix_set_add, NULL, NULL},
    {NULL}
};

/* Immutable Python binding identities. */
static PyMemberDef Mix_members[] = {
    {"server", T_OBJECT_EX, offsetof(Mix, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Mix, stream), READONLY, "Stream object."},
    {NULL}
};

/* Public summing, arithmetic and scheduling methods. */
static PyMethodDef Mix_methods[] =
{
    {"getServer", (PyCFunction)Mix_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Mix_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Mix_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Mix_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Mix_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setInput", (PyCFunction)Mix_setInput, METH_O, "Prepare a replacement input list."},
    {"setMul", (PyCFunction)Mix_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Mix_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Mix_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Mix_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python summing processor lifecycle, properties and arithmetic operators. */
static PyType_Slot MixType_slots[] =
{
    {Py_tp_dealloc, Mix_dealloc},
    {Py_tp_doc, "Ordered sum of prepared input streams; reassign input or call setInput after list edits."},
    {Py_tp_traverse, Mix_traverse},
    {Py_tp_clear, Mix_clear},
    {Py_tp_methods, Mix_methods},
    {Py_tp_members, Mix_members},
    {Py_tp_getset, Mix_getset},
    {Py_nb_add, Mix_add},
    {Py_nb_subtract, Mix_sub},
    {Py_nb_multiply, Mix_multiply},
    {Py_nb_true_divide, Mix_div},
    {Py_nb_inplace_add, Mix_inplace_add},
    {Py_nb_inplace_subtract, Mix_inplace_sub},
    {Py_nb_inplace_multiply, Mix_inplace_multiply},
    {Py_nb_inplace_true_divide, Mix_inplace_div},
    {Py_tp_new, Mix_new},
    {0, NULL}
};

/* Public extension type identity. */
static PyType_Spec MixType_spec =
{
    "_pyo.Mix_base",
    sizeof(Mix),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MixType_slots
};

PyTypeObject *PyoCreateMixType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MixType_spec, NULL);
}
