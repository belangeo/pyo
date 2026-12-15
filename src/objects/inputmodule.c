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

/* Python server/arithmetic ownership and concrete native capture reader. */
typedef struct
{
    asig_audio_HEAD
    asig_input dsp;
} Input;

static void Input_compute(Input *self)
{
    asig_input_process(&self->dsp);
}

static int Input_traverse(Input *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Input_clear(Input *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_input_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Input_dealloc(Input *self)
{
    pyo_GC_UNTRACK(self);
    Input_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Input_getServer(Input *self)
{
    GET_SERVER
}

static PyObject *Input_getStream(Input *self)
{
    GET_STREAM
}

static PyObject *Input_play(Input *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Input_stop(Input *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Input_setMul(Input *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Input_setAdd(Input *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Input_setDiv(Input *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Input_setSub(Input *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Input_multiply(Input *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Input_add(Input *self, PyObject *arg)
{
    ADD
}

static PyObject *Input_sub(Input *self, PyObject *arg)
{
    SUB
}

static PyObject *Input_div(Input *self, PyObject *arg)
{
    DIV
}

static PyObject *Input_inplace_multiply(Input *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Input_inplace_add(Input *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Input_inplace_sub(Input *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Input_inplace_div(Input *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Input_get_mul(Input *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Input_set_mul(Input *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Input_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Input_get_add(Input *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Input_set_add(Input *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Input_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Input_out(Input *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Input_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    int channel = 0;
    PyObject *mul = NULL, *add = NULL;
    /* Existing input constructor keyword order. */
    static char *keywords[] = {"chnl", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "|iOO", keywords, &channel, &mul, &add))
    {
        return NULL;
    }

    Input *self = (Input *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Server *server = (Server *)self->server;
    asig_status status = asig_input_init_from_server(
        &self->dsp,
        &server->dsp,
        &server->capture_input,
        channel,
        NULL
    );
    if (status != ASIG_OK)
    {
        if (status == ASIG_OUT_OF_MEMORY)
        {
            PyErr_NoMemory();
        }
        else
        {
            PyErr_SetString(PyExc_ValueError, "Invalid input configuration or capture descriptor.");
        }

        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Input_compute));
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

/* Native-backed properties and immutable binding identities for Input. */
static PyGetSetDef Input_getset[] = {
    {"mul", (getter)Input_get_mul, (setter)Input_set_mul, NULL, NULL},
    {"add", (getter)Input_get_add, (setter)Input_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Input. */
static PyMemberDef Input_members[] = {
    {"server", T_OBJECT_EX, offsetof(Input, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Input, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Input. */
static PyMethodDef Input_methods[] = {
    {"getServer", (PyCFunction)Input_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Input_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Input_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Input_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Input_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Input_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Input_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)Input_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)Input_setSub, METH_O, "setSub."},
    {NULL}
};

/* Python heap type slots for Input. */
static PyType_Slot InputType_slots[] = {
    {Py_tp_dealloc, Input_dealloc},
    {Py_tp_traverse, Input_traverse},
    {Py_tp_clear, Input_clear},
    {Py_tp_methods, Input_methods},
    {Py_tp_members, Input_members},
    {Py_tp_getset, Input_getset},
    {Py_tp_new, Input_new},
    {Py_nb_multiply, Input_multiply},
    {Py_nb_add, Input_add},
    {Py_nb_subtract, Input_sub},
    {Py_nb_true_divide, Input_div},
    {Py_nb_inplace_multiply, Input_inplace_multiply},
    {Py_nb_inplace_add, Input_inplace_add},
    {Py_nb_inplace_subtract, Input_inplace_sub},
    {Py_nb_inplace_true_divide, Input_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Input. */
static PyType_Spec InputType_spec = {
    "_pyo.Input_base", sizeof(Input), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, InputType_slots
};

PyTypeObject *PyoCreateInputType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &InputType_spec, NULL);
}
