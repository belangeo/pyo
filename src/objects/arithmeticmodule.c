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
#include "servermodule.h"
#include "dummymodule.h"
#include "asigmodule.h"

/* Python source references and owned native math_sin processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_math_sin dsp;
} M_Sin;

static void M_Sin_compute_next_data_frame(M_Sin *self)
{
    asig_math_sin_process(&self->dsp);
}

static int M_Sin_traverse(M_Sin *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);

    return 0;
}

static int M_Sin_clear(M_Sin *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_math_sin_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);

    return 0;
}

static void M_Sin_dealloc(M_Sin *self)
{
    pyo_GC_UNTRACK(self);
    M_Sin_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *M_Sin_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    M_Sin *self = (M_Sin *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(M_Sin_compute_next_data_frame));

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OO",
        keywords,
        &input,
        &mul,
        &add
    ))
    {
        Py_DECREF(self);

        return NULL;
    }

    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_math_sin_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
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
            PyErr_SetString(PyExc_ValueError, "Unsupported math processor configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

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

static PyObject *M_Sin_getServer(M_Sin *self)
{
    GET_SERVER
}

static PyObject *M_Sin_getStream(M_Sin *self)
{
    GET_STREAM
}

static PyObject *M_Sin_setMul(M_Sin *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Sin_setAdd(M_Sin *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Sin_setSub(M_Sin *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Sin_setDiv(M_Sin *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Sin_play(M_Sin *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *M_Sin_out(M_Sin *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *M_Sin_stop(M_Sin *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *M_Sin_multiply(M_Sin *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *M_Sin_inplace_multiply(M_Sin *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *M_Sin_add(M_Sin *self, PyObject *arg)
{
    ADD
}

static PyObject *M_Sin_inplace_add(M_Sin *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *M_Sin_sub(M_Sin *self, PyObject *arg)
{
    SUB
}

static PyObject *M_Sin_inplace_sub(M_Sin *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *M_Sin_div(M_Sin *self, PyObject *arg)
{
    DIV
}

static PyObject *M_Sin_inplace_div(M_Sin *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *M_Sin_getMulAttribute(M_Sin *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int M_Sin_setMulAttribute(M_Sin *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = M_Sin_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Sin_getAddAttribute(M_Sin *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int M_Sin_setAddAttribute(M_Sin *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = M_Sin_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Sin_getInputAttribute(M_Sin *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int M_Sin_setInputAttribute(M_Sin *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    Stream *stream = Asig_GetStream(value, self->dsp.base.bufsize);
    if (!stream)
    {
        return -1;
    }

    if (asig_math_sin_set_input(&self->dsp, stream->core) != ASIG_OK)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Invalid math input connection.");

        return -1;
    }

    PyObject *previous_input = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(value);
    self->input_stream = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef M_Sin_getset[] =
{
    {"input", (getter)M_Sin_getInputAttribute, (setter)M_Sin_setInputAttribute, NULL, NULL},
    {"mul", (getter)M_Sin_getMulAttribute, (setter)M_Sin_setMulAttribute, NULL, NULL},
    {"add", (getter)M_Sin_getAddAttribute, (setter)M_Sin_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python lifetime references. */
static PyMemberDef M_Sin_members[] =
{
    {"server", T_OBJECT_EX, offsetof(M_Sin, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(M_Sin, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Python math processor methods. */
static PyMethodDef M_Sin_methods[] =
{
    {"getServer", (PyCFunction)M_Sin_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)M_Sin_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)M_Sin_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)M_Sin_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"out", (PyCFunction)M_Sin_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setMul", (PyCFunction)M_Sin_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)M_Sin_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)M_Sin_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)M_Sin_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle and arithmetic slots. */
static PyType_Slot M_SinType_slots[] =
{
    {Py_tp_dealloc, M_Sin_dealloc},
    {Py_tp_doc, "M_Sin objects. Performs sin function on audio samples."},
    {Py_tp_traverse, M_Sin_traverse},
    {Py_tp_clear, M_Sin_clear},
    {Py_tp_methods, M_Sin_methods},
    {Py_tp_members, M_Sin_members},
    {Py_tp_getset, M_Sin_getset},
    {Py_nb_add, M_Sin_add},
    {Py_nb_subtract, M_Sin_sub},
    {Py_nb_multiply, M_Sin_multiply},
    {Py_nb_true_divide, M_Sin_div},
    {Py_nb_inplace_add, M_Sin_inplace_add},
    {Py_nb_inplace_subtract, M_Sin_inplace_sub},
    {Py_nb_inplace_multiply, M_Sin_inplace_multiply},
    {Py_nb_inplace_true_divide, M_Sin_inplace_div},
    {Py_tp_new, M_Sin_new},
    {0, NULL}
};

/* Module-local Python type specification. */
static PyType_Spec M_SinType_spec =
{
    "_pyo.M_Sin_base",
    sizeof(M_Sin),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    M_SinType_slots
};

PyTypeObject *PyoCreateMSinType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &M_SinType_spec, NULL);
}

/* Python source references and owned native math_cos processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_math_cos dsp;
} M_Cos;

static void M_Cos_compute_next_data_frame(M_Cos *self)
{
    asig_math_cos_process(&self->dsp);
}

static int M_Cos_traverse(M_Cos *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);

    return 0;
}

static int M_Cos_clear(M_Cos *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_math_cos_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);

    return 0;
}

static void M_Cos_dealloc(M_Cos *self)
{
    pyo_GC_UNTRACK(self);
    M_Cos_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *M_Cos_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    M_Cos *self = (M_Cos *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(M_Cos_compute_next_data_frame));

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OO",
        keywords,
        &input,
        &mul,
        &add
    ))
    {
        Py_DECREF(self);

        return NULL;
    }

    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_math_cos_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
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
            PyErr_SetString(PyExc_ValueError, "Unsupported math processor configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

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

static PyObject *M_Cos_getServer(M_Cos *self)
{
    GET_SERVER
}

static PyObject *M_Cos_getStream(M_Cos *self)
{
    GET_STREAM
}

static PyObject *M_Cos_setMul(M_Cos *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Cos_setAdd(M_Cos *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Cos_setSub(M_Cos *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Cos_setDiv(M_Cos *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Cos_play(M_Cos *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *M_Cos_out(M_Cos *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *M_Cos_stop(M_Cos *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *M_Cos_multiply(M_Cos *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *M_Cos_inplace_multiply(M_Cos *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *M_Cos_add(M_Cos *self, PyObject *arg)
{
    ADD
}

static PyObject *M_Cos_inplace_add(M_Cos *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *M_Cos_sub(M_Cos *self, PyObject *arg)
{
    SUB
}

static PyObject *M_Cos_inplace_sub(M_Cos *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *M_Cos_div(M_Cos *self, PyObject *arg)
{
    DIV
}

static PyObject *M_Cos_inplace_div(M_Cos *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *M_Cos_getMulAttribute(M_Cos *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int M_Cos_setMulAttribute(M_Cos *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = M_Cos_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Cos_getAddAttribute(M_Cos *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int M_Cos_setAddAttribute(M_Cos *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = M_Cos_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Cos_getInputAttribute(M_Cos *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int M_Cos_setInputAttribute(M_Cos *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    Stream *stream = Asig_GetStream(value, self->dsp.base.bufsize);
    if (!stream)
    {
        return -1;
    }

    if (asig_math_cos_set_input(&self->dsp, stream->core) != ASIG_OK)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Invalid math input connection.");

        return -1;
    }

    PyObject *previous_input = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(value);
    self->input_stream = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef M_Cos_getset[] =
{
    {"input", (getter)M_Cos_getInputAttribute, (setter)M_Cos_setInputAttribute, NULL, NULL},
    {"mul", (getter)M_Cos_getMulAttribute, (setter)M_Cos_setMulAttribute, NULL, NULL},
    {"add", (getter)M_Cos_getAddAttribute, (setter)M_Cos_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python lifetime references. */
static PyMemberDef M_Cos_members[] =
{
    {"server", T_OBJECT_EX, offsetof(M_Cos, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(M_Cos, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Python math processor methods. */
static PyMethodDef M_Cos_methods[] =
{
    {"getServer", (PyCFunction)M_Cos_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)M_Cos_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)M_Cos_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)M_Cos_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"out", (PyCFunction)M_Cos_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setMul", (PyCFunction)M_Cos_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)M_Cos_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)M_Cos_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)M_Cos_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle and arithmetic slots. */
static PyType_Slot M_CosType_slots[] =
{
    {Py_tp_dealloc, M_Cos_dealloc},
    {Py_tp_doc, "M_Cos objects. Performs sin function on audio samples."},
    {Py_tp_traverse, M_Cos_traverse},
    {Py_tp_clear, M_Cos_clear},
    {Py_tp_methods, M_Cos_methods},
    {Py_tp_members, M_Cos_members},
    {Py_tp_getset, M_Cos_getset},
    {Py_nb_add, M_Cos_add},
    {Py_nb_subtract, M_Cos_sub},
    {Py_nb_multiply, M_Cos_multiply},
    {Py_nb_true_divide, M_Cos_div},
    {Py_nb_inplace_add, M_Cos_inplace_add},
    {Py_nb_inplace_subtract, M_Cos_inplace_sub},
    {Py_nb_inplace_multiply, M_Cos_inplace_multiply},
    {Py_nb_inplace_true_divide, M_Cos_inplace_div},
    {Py_tp_new, M_Cos_new},
    {0, NULL}
};

/* Module-local Python type specification. */
static PyType_Spec M_CosType_spec =
{
    "_pyo.M_Cos_base",
    sizeof(M_Cos),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    M_CosType_slots
};

PyTypeObject *PyoCreateMCosType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &M_CosType_spec, NULL);
}

/* Python source references and owned native math_tan processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_math_tan dsp;
} M_Tan;

static void M_Tan_compute_next_data_frame(M_Tan *self)
{
    asig_math_tan_process(&self->dsp);
}

static int M_Tan_traverse(M_Tan *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);

    return 0;
}

static int M_Tan_clear(M_Tan *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_math_tan_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);

    return 0;
}

static void M_Tan_dealloc(M_Tan *self)
{
    pyo_GC_UNTRACK(self);
    M_Tan_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *M_Tan_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    M_Tan *self = (M_Tan *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(M_Tan_compute_next_data_frame));

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OO",
        keywords,
        &input,
        &mul,
        &add
    ))
    {
        Py_DECREF(self);

        return NULL;
    }

    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_math_tan_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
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
            PyErr_SetString(PyExc_ValueError, "Unsupported math processor configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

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

static PyObject *M_Tan_getServer(M_Tan *self)
{
    GET_SERVER
}

static PyObject *M_Tan_getStream(M_Tan *self)
{
    GET_STREAM
}

static PyObject *M_Tan_setMul(M_Tan *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Tan_setAdd(M_Tan *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Tan_setSub(M_Tan *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Tan_setDiv(M_Tan *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Tan_play(M_Tan *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *M_Tan_out(M_Tan *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *M_Tan_stop(M_Tan *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *M_Tan_multiply(M_Tan *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *M_Tan_inplace_multiply(M_Tan *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *M_Tan_add(M_Tan *self, PyObject *arg)
{
    ADD
}

static PyObject *M_Tan_inplace_add(M_Tan *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *M_Tan_sub(M_Tan *self, PyObject *arg)
{
    SUB
}

static PyObject *M_Tan_inplace_sub(M_Tan *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *M_Tan_div(M_Tan *self, PyObject *arg)
{
    DIV
}

static PyObject *M_Tan_inplace_div(M_Tan *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *M_Tan_getMulAttribute(M_Tan *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int M_Tan_setMulAttribute(M_Tan *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = M_Tan_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Tan_getAddAttribute(M_Tan *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int M_Tan_setAddAttribute(M_Tan *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = M_Tan_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Tan_getInputAttribute(M_Tan *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int M_Tan_setInputAttribute(M_Tan *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    Stream *stream = Asig_GetStream(value, self->dsp.base.bufsize);
    if (!stream)
    {
        return -1;
    }

    if (asig_math_tan_set_input(&self->dsp, stream->core) != ASIG_OK)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Invalid math input connection.");

        return -1;
    }

    PyObject *previous_input = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(value);
    self->input_stream = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef M_Tan_getset[] =
{
    {"input", (getter)M_Tan_getInputAttribute, (setter)M_Tan_setInputAttribute, NULL, NULL},
    {"mul", (getter)M_Tan_getMulAttribute, (setter)M_Tan_setMulAttribute, NULL, NULL},
    {"add", (getter)M_Tan_getAddAttribute, (setter)M_Tan_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python lifetime references. */
static PyMemberDef M_Tan_members[] =
{
    {"server", T_OBJECT_EX, offsetof(M_Tan, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(M_Tan, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Python math processor methods. */
static PyMethodDef M_Tan_methods[] =
{
    {"getServer", (PyCFunction)M_Tan_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)M_Tan_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)M_Tan_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)M_Tan_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"out", (PyCFunction)M_Tan_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setMul", (PyCFunction)M_Tan_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)M_Tan_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)M_Tan_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)M_Tan_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle and arithmetic slots. */
static PyType_Slot M_TanType_slots[] =
{
    {Py_tp_dealloc, M_Tan_dealloc},
    {Py_tp_doc, "M_Tan objects. Performs sin function on audio samples."},
    {Py_tp_traverse, M_Tan_traverse},
    {Py_tp_clear, M_Tan_clear},
    {Py_tp_methods, M_Tan_methods},
    {Py_tp_members, M_Tan_members},
    {Py_tp_getset, M_Tan_getset},
    {Py_nb_add, M_Tan_add},
    {Py_nb_subtract, M_Tan_sub},
    {Py_nb_multiply, M_Tan_multiply},
    {Py_nb_true_divide, M_Tan_div},
    {Py_nb_inplace_add, M_Tan_inplace_add},
    {Py_nb_inplace_subtract, M_Tan_inplace_sub},
    {Py_nb_inplace_multiply, M_Tan_inplace_multiply},
    {Py_nb_inplace_true_divide, M_Tan_inplace_div},
    {Py_tp_new, M_Tan_new},
    {0, NULL}
};

/* Module-local Python type specification. */
static PyType_Spec M_TanType_spec =
{
    "_pyo.M_Tan_base",
    sizeof(M_Tan),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    M_TanType_slots
};

PyTypeObject *PyoCreateMTanType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &M_TanType_spec, NULL);
}

/* Python source references and owned native math_abs processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_math_abs dsp;
} M_Abs;

static void M_Abs_compute_next_data_frame(M_Abs *self)
{
    asig_math_abs_process(&self->dsp);
}

static int M_Abs_traverse(M_Abs *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);

    return 0;
}

static int M_Abs_clear(M_Abs *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_math_abs_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);

    return 0;
}

static void M_Abs_dealloc(M_Abs *self)
{
    pyo_GC_UNTRACK(self);
    M_Abs_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *M_Abs_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    M_Abs *self = (M_Abs *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(M_Abs_compute_next_data_frame));

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OO",
        keywords,
        &input,
        &mul,
        &add
    ))
    {
        Py_DECREF(self);

        return NULL;
    }

    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_math_abs_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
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
            PyErr_SetString(PyExc_ValueError, "Unsupported math processor configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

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

static PyObject *M_Abs_getServer(M_Abs *self)
{
    GET_SERVER
}

static PyObject *M_Abs_getStream(M_Abs *self)
{
    GET_STREAM
}

static PyObject *M_Abs_setMul(M_Abs *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Abs_setAdd(M_Abs *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Abs_setSub(M_Abs *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Abs_setDiv(M_Abs *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Abs_play(M_Abs *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *M_Abs_out(M_Abs *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *M_Abs_stop(M_Abs *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *M_Abs_multiply(M_Abs *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *M_Abs_inplace_multiply(M_Abs *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *M_Abs_add(M_Abs *self, PyObject *arg)
{
    ADD
}

static PyObject *M_Abs_inplace_add(M_Abs *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *M_Abs_sub(M_Abs *self, PyObject *arg)
{
    SUB
}

static PyObject *M_Abs_inplace_sub(M_Abs *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *M_Abs_div(M_Abs *self, PyObject *arg)
{
    DIV
}

static PyObject *M_Abs_inplace_div(M_Abs *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *M_Abs_getMulAttribute(M_Abs *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int M_Abs_setMulAttribute(M_Abs *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = M_Abs_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Abs_getAddAttribute(M_Abs *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int M_Abs_setAddAttribute(M_Abs *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = M_Abs_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Abs_getInputAttribute(M_Abs *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int M_Abs_setInputAttribute(M_Abs *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    Stream *stream = Asig_GetStream(value, self->dsp.base.bufsize);
    if (!stream)
    {
        return -1;
    }

    if (asig_math_abs_set_input(&self->dsp, stream->core) != ASIG_OK)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Invalid math input connection.");

        return -1;
    }

    PyObject *previous_input = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(value);
    self->input_stream = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef M_Abs_getset[] =
{
    {"input", (getter)M_Abs_getInputAttribute, (setter)M_Abs_setInputAttribute, NULL, NULL},
    {"mul", (getter)M_Abs_getMulAttribute, (setter)M_Abs_setMulAttribute, NULL, NULL},
    {"add", (getter)M_Abs_getAddAttribute, (setter)M_Abs_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python lifetime references. */
static PyMemberDef M_Abs_members[] =
{
    {"server", T_OBJECT_EX, offsetof(M_Abs, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(M_Abs, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Python math processor methods. */
static PyMethodDef M_Abs_methods[] =
{
    {"getServer", (PyCFunction)M_Abs_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)M_Abs_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)M_Abs_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)M_Abs_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"out", (PyCFunction)M_Abs_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setMul", (PyCFunction)M_Abs_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)M_Abs_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)M_Abs_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)M_Abs_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle and arithmetic slots. */
static PyType_Slot M_AbsType_slots[] =
{
    {Py_tp_dealloc, M_Abs_dealloc},
    {Py_tp_doc, "M_Abs objects. Performs abs function on audio samples."},
    {Py_tp_traverse, M_Abs_traverse},
    {Py_tp_clear, M_Abs_clear},
    {Py_tp_methods, M_Abs_methods},
    {Py_tp_members, M_Abs_members},
    {Py_tp_getset, M_Abs_getset},
    {Py_nb_add, M_Abs_add},
    {Py_nb_subtract, M_Abs_sub},
    {Py_nb_multiply, M_Abs_multiply},
    {Py_nb_true_divide, M_Abs_div},
    {Py_nb_inplace_add, M_Abs_inplace_add},
    {Py_nb_inplace_subtract, M_Abs_inplace_sub},
    {Py_nb_inplace_multiply, M_Abs_inplace_multiply},
    {Py_nb_inplace_true_divide, M_Abs_inplace_div},
    {Py_tp_new, M_Abs_new},
    {0, NULL}
};

/* Module-local Python type specification. */
static PyType_Spec M_AbsType_spec =
{
    "_pyo.M_Abs_base",
    sizeof(M_Abs),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    M_AbsType_slots
};

PyTypeObject *PyoCreateMAbsType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &M_AbsType_spec, NULL);
}

/* Python source references and owned native math_sqrt processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_math_sqrt dsp;
} M_Sqrt;

static void M_Sqrt_compute_next_data_frame(M_Sqrt *self)
{
    asig_math_sqrt_process(&self->dsp);
}

static int M_Sqrt_traverse(M_Sqrt *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);

    return 0;
}

static int M_Sqrt_clear(M_Sqrt *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_math_sqrt_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);

    return 0;
}

static void M_Sqrt_dealloc(M_Sqrt *self)
{
    pyo_GC_UNTRACK(self);
    M_Sqrt_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *M_Sqrt_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    M_Sqrt *self = (M_Sqrt *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(M_Sqrt_compute_next_data_frame));

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OO",
        keywords,
        &input,
        &mul,
        &add
    ))
    {
        Py_DECREF(self);

        return NULL;
    }

    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_math_sqrt_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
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
            PyErr_SetString(PyExc_ValueError, "Unsupported math processor configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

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

static PyObject *M_Sqrt_getServer(M_Sqrt *self)
{
    GET_SERVER
}

static PyObject *M_Sqrt_getStream(M_Sqrt *self)
{
    GET_STREAM
}

static PyObject *M_Sqrt_setMul(M_Sqrt *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Sqrt_setAdd(M_Sqrt *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Sqrt_setSub(M_Sqrt *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Sqrt_setDiv(M_Sqrt *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Sqrt_play(M_Sqrt *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *M_Sqrt_out(M_Sqrt *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *M_Sqrt_stop(M_Sqrt *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *M_Sqrt_multiply(M_Sqrt *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *M_Sqrt_inplace_multiply(M_Sqrt *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *M_Sqrt_add(M_Sqrt *self, PyObject *arg)
{
    ADD
}

static PyObject *M_Sqrt_inplace_add(M_Sqrt *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *M_Sqrt_sub(M_Sqrt *self, PyObject *arg)
{
    SUB
}

static PyObject *M_Sqrt_inplace_sub(M_Sqrt *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *M_Sqrt_div(M_Sqrt *self, PyObject *arg)
{
    DIV
}

static PyObject *M_Sqrt_inplace_div(M_Sqrt *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *M_Sqrt_getMulAttribute(M_Sqrt *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int M_Sqrt_setMulAttribute(M_Sqrt *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = M_Sqrt_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Sqrt_getAddAttribute(M_Sqrt *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int M_Sqrt_setAddAttribute(M_Sqrt *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = M_Sqrt_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Sqrt_getInputAttribute(M_Sqrt *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int M_Sqrt_setInputAttribute(M_Sqrt *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    Stream *stream = Asig_GetStream(value, self->dsp.base.bufsize);
    if (!stream)
    {
        return -1;
    }

    if (asig_math_sqrt_set_input(&self->dsp, stream->core) != ASIG_OK)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Invalid math input connection.");

        return -1;
    }

    PyObject *previous_input = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(value);
    self->input_stream = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef M_Sqrt_getset[] =
{
    {"input", (getter)M_Sqrt_getInputAttribute, (setter)M_Sqrt_setInputAttribute, NULL, NULL},
    {"mul", (getter)M_Sqrt_getMulAttribute, (setter)M_Sqrt_setMulAttribute, NULL, NULL},
    {"add", (getter)M_Sqrt_getAddAttribute, (setter)M_Sqrt_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python lifetime references. */
static PyMemberDef M_Sqrt_members[] =
{
    {"server", T_OBJECT_EX, offsetof(M_Sqrt, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(M_Sqrt, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Python math processor methods. */
static PyMethodDef M_Sqrt_methods[] =
{
    {"getServer", (PyCFunction)M_Sqrt_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)M_Sqrt_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)M_Sqrt_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)M_Sqrt_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"out", (PyCFunction)M_Sqrt_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setMul", (PyCFunction)M_Sqrt_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)M_Sqrt_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)M_Sqrt_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)M_Sqrt_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle and arithmetic slots. */
static PyType_Slot M_SqrtType_slots[] =
{
    {Py_tp_dealloc, M_Sqrt_dealloc},
    {Py_tp_doc, "M_Sqrt objects. Performs sqrt function on audio samples."},
    {Py_tp_traverse, M_Sqrt_traverse},
    {Py_tp_clear, M_Sqrt_clear},
    {Py_tp_methods, M_Sqrt_methods},
    {Py_tp_members, M_Sqrt_members},
    {Py_tp_getset, M_Sqrt_getset},
    {Py_nb_add, M_Sqrt_add},
    {Py_nb_subtract, M_Sqrt_sub},
    {Py_nb_multiply, M_Sqrt_multiply},
    {Py_nb_true_divide, M_Sqrt_div},
    {Py_nb_inplace_add, M_Sqrt_inplace_add},
    {Py_nb_inplace_subtract, M_Sqrt_inplace_sub},
    {Py_nb_inplace_multiply, M_Sqrt_inplace_multiply},
    {Py_nb_inplace_true_divide, M_Sqrt_inplace_div},
    {Py_tp_new, M_Sqrt_new},
    {0, NULL}
};

/* Module-local Python type specification. */
static PyType_Spec M_SqrtType_spec =
{
    "_pyo.M_Sqrt_base",
    sizeof(M_Sqrt),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    M_SqrtType_slots
};

PyTypeObject *PyoCreateMSqrtType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &M_SqrtType_spec, NULL);
}

/* Python source references and owned native math_log processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_math_log dsp;
} M_Log;

static void M_Log_compute_next_data_frame(M_Log *self)
{
    asig_math_log_process(&self->dsp);
}

static int M_Log_traverse(M_Log *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);

    return 0;
}

static int M_Log_clear(M_Log *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_math_log_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);

    return 0;
}

static void M_Log_dealloc(M_Log *self)
{
    pyo_GC_UNTRACK(self);
    M_Log_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *M_Log_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    M_Log *self = (M_Log *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(M_Log_compute_next_data_frame));

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OO",
        keywords,
        &input,
        &mul,
        &add
    ))
    {
        Py_DECREF(self);

        return NULL;
    }

    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_math_log_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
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
            PyErr_SetString(PyExc_ValueError, "Unsupported math processor configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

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

static PyObject *M_Log_getServer(M_Log *self)
{
    GET_SERVER
}

static PyObject *M_Log_getStream(M_Log *self)
{
    GET_STREAM
}

static PyObject *M_Log_setMul(M_Log *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Log_setAdd(M_Log *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Log_setSub(M_Log *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Log_setDiv(M_Log *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Log_play(M_Log *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *M_Log_out(M_Log *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *M_Log_stop(M_Log *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *M_Log_multiply(M_Log *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *M_Log_inplace_multiply(M_Log *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *M_Log_add(M_Log *self, PyObject *arg)
{
    ADD
}

static PyObject *M_Log_inplace_add(M_Log *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *M_Log_sub(M_Log *self, PyObject *arg)
{
    SUB
}

static PyObject *M_Log_inplace_sub(M_Log *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *M_Log_div(M_Log *self, PyObject *arg)
{
    DIV
}

static PyObject *M_Log_inplace_div(M_Log *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *M_Log_getMulAttribute(M_Log *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int M_Log_setMulAttribute(M_Log *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = M_Log_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Log_getAddAttribute(M_Log *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int M_Log_setAddAttribute(M_Log *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = M_Log_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Log_getInputAttribute(M_Log *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int M_Log_setInputAttribute(M_Log *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    Stream *stream = Asig_GetStream(value, self->dsp.base.bufsize);
    if (!stream)
    {
        return -1;
    }

    if (asig_math_log_set_input(&self->dsp, stream->core) != ASIG_OK)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Invalid math input connection.");

        return -1;
    }

    PyObject *previous_input = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(value);
    self->input_stream = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef M_Log_getset[] =
{
    {"input", (getter)M_Log_getInputAttribute, (setter)M_Log_setInputAttribute, NULL, NULL},
    {"mul", (getter)M_Log_getMulAttribute, (setter)M_Log_setMulAttribute, NULL, NULL},
    {"add", (getter)M_Log_getAddAttribute, (setter)M_Log_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python lifetime references. */
static PyMemberDef M_Log_members[] =
{
    {"server", T_OBJECT_EX, offsetof(M_Log, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(M_Log, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Python math processor methods. */
static PyMethodDef M_Log_methods[] =
{
    {"getServer", (PyCFunction)M_Log_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)M_Log_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)M_Log_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)M_Log_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"out", (PyCFunction)M_Log_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setMul", (PyCFunction)M_Log_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)M_Log_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)M_Log_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)M_Log_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle and arithmetic slots. */
static PyType_Slot M_LogType_slots[] =
{
    {Py_tp_dealloc, M_Log_dealloc},
    {Py_tp_doc, "M_Log objects. Performs natural log function on audio samples."},
    {Py_tp_traverse, M_Log_traverse},
    {Py_tp_clear, M_Log_clear},
    {Py_tp_methods, M_Log_methods},
    {Py_tp_members, M_Log_members},
    {Py_tp_getset, M_Log_getset},
    {Py_nb_add, M_Log_add},
    {Py_nb_subtract, M_Log_sub},
    {Py_nb_multiply, M_Log_multiply},
    {Py_nb_true_divide, M_Log_div},
    {Py_nb_inplace_add, M_Log_inplace_add},
    {Py_nb_inplace_subtract, M_Log_inplace_sub},
    {Py_nb_inplace_multiply, M_Log_inplace_multiply},
    {Py_nb_inplace_true_divide, M_Log_inplace_div},
    {Py_tp_new, M_Log_new},
    {0, NULL}
};

/* Module-local Python type specification. */
static PyType_Spec M_LogType_spec =
{
    "_pyo.M_Log_base",
    sizeof(M_Log),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    M_LogType_slots
};

PyTypeObject *PyoCreateMLogType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &M_LogType_spec, NULL);
}

/* Python source references and owned native math_log10 processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_math_log10 dsp;
} M_Log10;

static void M_Log10_compute_next_data_frame(M_Log10 *self)
{
    asig_math_log10_process(&self->dsp);
}

static int M_Log10_traverse(M_Log10 *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);

    return 0;
}

static int M_Log10_clear(M_Log10 *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_math_log10_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);

    return 0;
}

static void M_Log10_dealloc(M_Log10 *self)
{
    pyo_GC_UNTRACK(self);
    M_Log10_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *M_Log10_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    M_Log10 *self = (M_Log10 *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(M_Log10_compute_next_data_frame));

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OO",
        keywords,
        &input,
        &mul,
        &add
    ))
    {
        Py_DECREF(self);

        return NULL;
    }

    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_math_log10_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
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
            PyErr_SetString(PyExc_ValueError, "Unsupported math processor configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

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

static PyObject *M_Log10_getServer(M_Log10 *self)
{
    GET_SERVER
}

static PyObject *M_Log10_getStream(M_Log10 *self)
{
    GET_STREAM
}

static PyObject *M_Log10_setMul(M_Log10 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Log10_setAdd(M_Log10 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Log10_setSub(M_Log10 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Log10_setDiv(M_Log10 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Log10_play(M_Log10 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *M_Log10_out(M_Log10 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *M_Log10_stop(M_Log10 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *M_Log10_multiply(M_Log10 *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *M_Log10_inplace_multiply(M_Log10 *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *M_Log10_add(M_Log10 *self, PyObject *arg)
{
    ADD
}

static PyObject *M_Log10_inplace_add(M_Log10 *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *M_Log10_sub(M_Log10 *self, PyObject *arg)
{
    SUB
}

static PyObject *M_Log10_inplace_sub(M_Log10 *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *M_Log10_div(M_Log10 *self, PyObject *arg)
{
    DIV
}

static PyObject *M_Log10_inplace_div(M_Log10 *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *M_Log10_getMulAttribute(M_Log10 *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int M_Log10_setMulAttribute(M_Log10 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = M_Log10_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Log10_getAddAttribute(M_Log10 *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int M_Log10_setAddAttribute(M_Log10 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = M_Log10_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Log10_getInputAttribute(M_Log10 *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int M_Log10_setInputAttribute(M_Log10 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    Stream *stream = Asig_GetStream(value, self->dsp.base.bufsize);
    if (!stream)
    {
        return -1;
    }

    if (asig_math_log10_set_input(&self->dsp, stream->core) != ASIG_OK)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Invalid math input connection.");

        return -1;
    }

    PyObject *previous_input = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(value);
    self->input_stream = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef M_Log10_getset[] =
{
    {"input", (getter)M_Log10_getInputAttribute, (setter)M_Log10_setInputAttribute, NULL, NULL},
    {"mul", (getter)M_Log10_getMulAttribute, (setter)M_Log10_setMulAttribute, NULL, NULL},
    {"add", (getter)M_Log10_getAddAttribute, (setter)M_Log10_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python lifetime references. */
static PyMemberDef M_Log10_members[] =
{
    {"server", T_OBJECT_EX, offsetof(M_Log10, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(M_Log10, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Python math processor methods. */
static PyMethodDef M_Log10_methods[] =
{
    {"getServer", (PyCFunction)M_Log10_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)M_Log10_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)M_Log10_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)M_Log10_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"out", (PyCFunction)M_Log10_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setMul", (PyCFunction)M_Log10_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)M_Log10_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)M_Log10_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)M_Log10_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle and arithmetic slots. */
static PyType_Slot M_Log10Type_slots[] =
{
    {Py_tp_dealloc, M_Log10_dealloc},
    {Py_tp_doc, "M_Log10 objects. Performs base 10 log function on audio samples."},
    {Py_tp_traverse, M_Log10_traverse},
    {Py_tp_clear, M_Log10_clear},
    {Py_tp_methods, M_Log10_methods},
    {Py_tp_members, M_Log10_members},
    {Py_tp_getset, M_Log10_getset},
    {Py_nb_add, M_Log10_add},
    {Py_nb_subtract, M_Log10_sub},
    {Py_nb_multiply, M_Log10_multiply},
    {Py_nb_true_divide, M_Log10_div},
    {Py_nb_inplace_add, M_Log10_inplace_add},
    {Py_nb_inplace_subtract, M_Log10_inplace_sub},
    {Py_nb_inplace_multiply, M_Log10_inplace_multiply},
    {Py_nb_inplace_true_divide, M_Log10_inplace_div},
    {Py_tp_new, M_Log10_new},
    {0, NULL}
};

/* Module-local Python type specification. */
static PyType_Spec M_Log10Type_spec =
{
    "_pyo.M_Log10_base",
    sizeof(M_Log10),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    M_Log10Type_slots
};

PyTypeObject *PyoCreateMLog10Type(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &M_Log10Type_spec, NULL);
}

/* Python source references and owned native math_log2 processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_math_log2 dsp;
} M_Log2;

static void M_Log2_compute_next_data_frame(M_Log2 *self)
{
    asig_math_log2_process(&self->dsp);
}

static int M_Log2_traverse(M_Log2 *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);

    return 0;
}

static int M_Log2_clear(M_Log2 *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_math_log2_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);

    return 0;
}

static void M_Log2_dealloc(M_Log2 *self)
{
    pyo_GC_UNTRACK(self);
    M_Log2_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *M_Log2_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    M_Log2 *self = (M_Log2 *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(M_Log2_compute_next_data_frame));

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OO",
        keywords,
        &input,
        &mul,
        &add
    ))
    {
        Py_DECREF(self);

        return NULL;
    }

    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_math_log2_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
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
            PyErr_SetString(PyExc_ValueError, "Unsupported math processor configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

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

static PyObject *M_Log2_getServer(M_Log2 *self)
{
    GET_SERVER
}

static PyObject *M_Log2_getStream(M_Log2 *self)
{
    GET_STREAM
}

static PyObject *M_Log2_setMul(M_Log2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Log2_setAdd(M_Log2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Log2_setSub(M_Log2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Log2_setDiv(M_Log2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Log2_play(M_Log2 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *M_Log2_out(M_Log2 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *M_Log2_stop(M_Log2 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *M_Log2_multiply(M_Log2 *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *M_Log2_inplace_multiply(M_Log2 *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *M_Log2_add(M_Log2 *self, PyObject *arg)
{
    ADD
}

static PyObject *M_Log2_inplace_add(M_Log2 *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *M_Log2_sub(M_Log2 *self, PyObject *arg)
{
    SUB
}

static PyObject *M_Log2_inplace_sub(M_Log2 *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *M_Log2_div(M_Log2 *self, PyObject *arg)
{
    DIV
}

static PyObject *M_Log2_inplace_div(M_Log2 *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *M_Log2_getMulAttribute(M_Log2 *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int M_Log2_setMulAttribute(M_Log2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = M_Log2_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Log2_getAddAttribute(M_Log2 *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int M_Log2_setAddAttribute(M_Log2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = M_Log2_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Log2_getInputAttribute(M_Log2 *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int M_Log2_setInputAttribute(M_Log2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    Stream *stream = Asig_GetStream(value, self->dsp.base.bufsize);
    if (!stream)
    {
        return -1;
    }

    if (asig_math_log2_set_input(&self->dsp, stream->core) != ASIG_OK)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Invalid math input connection.");

        return -1;
    }

    PyObject *previous_input = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(value);
    self->input_stream = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef M_Log2_getset[] =
{
    {"input", (getter)M_Log2_getInputAttribute, (setter)M_Log2_setInputAttribute, NULL, NULL},
    {"mul", (getter)M_Log2_getMulAttribute, (setter)M_Log2_setMulAttribute, NULL, NULL},
    {"add", (getter)M_Log2_getAddAttribute, (setter)M_Log2_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python lifetime references. */
static PyMemberDef M_Log2_members[] =
{
    {"server", T_OBJECT_EX, offsetof(M_Log2, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(M_Log2, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Python math processor methods. */
static PyMethodDef M_Log2_methods[] =
{
    {"getServer", (PyCFunction)M_Log2_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)M_Log2_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)M_Log2_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)M_Log2_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"out", (PyCFunction)M_Log2_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setMul", (PyCFunction)M_Log2_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)M_Log2_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)M_Log2_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)M_Log2_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle and arithmetic slots. */
static PyType_Slot M_Log2Type_slots[] =
{
    {Py_tp_dealloc, M_Log2_dealloc},
    {Py_tp_doc, "M_Log2 objects. Performs base 2 log function on audio samples."},
    {Py_tp_traverse, M_Log2_traverse},
    {Py_tp_clear, M_Log2_clear},
    {Py_tp_methods, M_Log2_methods},
    {Py_tp_members, M_Log2_members},
    {Py_tp_getset, M_Log2_getset},
    {Py_nb_add, M_Log2_add},
    {Py_nb_subtract, M_Log2_sub},
    {Py_nb_multiply, M_Log2_multiply},
    {Py_nb_true_divide, M_Log2_div},
    {Py_nb_inplace_add, M_Log2_inplace_add},
    {Py_nb_inplace_subtract, M_Log2_inplace_sub},
    {Py_nb_inplace_multiply, M_Log2_inplace_multiply},
    {Py_nb_inplace_true_divide, M_Log2_inplace_div},
    {Py_tp_new, M_Log2_new},
    {0, NULL}
};

/* Module-local Python type specification. */
static PyType_Spec M_Log2Type_spec =
{
    "_pyo.M_Log2_base",
    sizeof(M_Log2),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    M_Log2Type_slots
};

PyTypeObject *PyoCreateMLog2Type(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &M_Log2Type_spec, NULL);
}

/* Python source references and owned native math_pow processor. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter base;
    AsigParameter exponent;
    asig_math_pow dsp;
} M_Pow;

static void M_Pow_applyBase(void *context, double value, const asig_stream *source)
{
    asig_math_pow *self = context;
    asig_status status;
    if (source)
    {
        status = asig_math_pow_set_base_stream(self, source);
    }
    else
    {
        status = asig_math_pow_set_base(self, value);
    }

    if (status != ASIG_OK)
    {
        PyErr_SetString(PyExc_ValueError, "Invalid base connection.");
    }
}

static void M_Pow_applyExponent(void *context, double value, const asig_stream *source)
{
    asig_math_pow *self = context;
    asig_status status;
    if (source)
    {
        status = asig_math_pow_set_exponent_stream(self, source);
    }
    else
    {
        status = asig_math_pow_set_exponent(self, value);
    }

    if (status != ASIG_OK)
    {
        PyErr_SetString(PyExc_ValueError, "Invalid exponent connection.");
    }
}

static void M_Pow_compute_next_data_frame(M_Pow *self)
{
    asig_math_pow_process(&self->dsp);
}

static int M_Pow_traverse(M_Pow *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->base.object);
    Py_VISIT(self->base.stream);
    Py_VISIT(self->exponent.object);
    Py_VISIT(self->exponent.stream);

    return 0;
}

static int M_Pow_clear(M_Pow *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_math_pow_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->base);
    Asig_ClearParameter(&self->exponent);

    return 0;
}

static void M_Pow_dealloc(M_Pow *self)
{
    pyo_GC_UNTRACK(self);
    M_Pow_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *M_Pow_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *base = NULL, *exponent = NULL, *mul = NULL, *add = NULL;
    M_Pow *self = (M_Pow *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(M_Pow_compute_next_data_frame));

    /* Public constructor keyword order. */
    static char *keywords[] = {"base", "exponent", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "|OOOO",
        keywords,
        &base,
        &exponent,
        &mul,
        &add
    ))
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_math_pow_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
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
            PyErr_SetString(PyExc_ValueError, "Unsupported math processor configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (base)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setBase", base);
    }

    if (exponent)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setExponent", exponent);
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

static PyObject *M_Pow_getServer(M_Pow *self)
{
    GET_SERVER
}

static PyObject *M_Pow_getStream(M_Pow *self)
{
    GET_STREAM
}

static PyObject *M_Pow_setMul(M_Pow *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Pow_setAdd(M_Pow *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Pow_setSub(M_Pow *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Pow_setDiv(M_Pow *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Pow_play(M_Pow *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *M_Pow_out(M_Pow *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *M_Pow_stop(M_Pow *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *M_Pow_multiply(M_Pow *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *M_Pow_inplace_multiply(M_Pow *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *M_Pow_add(M_Pow *self, PyObject *arg)
{
    ADD
}

static PyObject *M_Pow_inplace_add(M_Pow *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *M_Pow_sub(M_Pow *self, PyObject *arg)
{
    SUB
}

static PyObject *M_Pow_inplace_sub(M_Pow *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *M_Pow_div(M_Pow *self, PyObject *arg)
{
    DIV
}

static PyObject *M_Pow_inplace_div(M_Pow *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *M_Pow_setBase(M_Pow *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->base, M_Pow_applyBase, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *M_Pow_setExponent(M_Pow *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->exponent, M_Pow_applyExponent, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *M_Pow_getBaseAttribute(M_Pow *self, void *closure)
{
    return Asig_GetParameter(&self->base, self->dsp.base_value);
}

static int M_Pow_setBaseAttribute(M_Pow *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete base.");

        return -1;
    }

    PyObject *result = M_Pow_setBase(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Pow_getExponentAttribute(M_Pow *self, void *closure)
{
    return Asig_GetParameter(&self->exponent, self->dsp.exponent);
}

static int M_Pow_setExponentAttribute(M_Pow *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete exponent.");

        return -1;
    }

    PyObject *result = M_Pow_setExponent(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Pow_getMulAttribute(M_Pow *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int M_Pow_setMulAttribute(M_Pow *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = M_Pow_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Pow_getAddAttribute(M_Pow *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int M_Pow_setAddAttribute(M_Pow *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = M_Pow_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef M_Pow_getset[] =
{
    {"base", (getter)M_Pow_getBaseAttribute, (setter)M_Pow_setBaseAttribute, NULL, NULL},
    {"exponent", (getter)M_Pow_getExponentAttribute, (setter)M_Pow_setExponentAttribute, NULL, NULL},
    {"mul", (getter)M_Pow_getMulAttribute, (setter)M_Pow_setMulAttribute, NULL, NULL},
    {"add", (getter)M_Pow_getAddAttribute, (setter)M_Pow_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python lifetime references. */
static PyMemberDef M_Pow_members[] =
{
    {"server", T_OBJECT_EX, offsetof(M_Pow, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(M_Pow, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Python math processor methods. */
static PyMethodDef M_Pow_methods[] =
{
    {"getServer", (PyCFunction)M_Pow_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)M_Pow_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)M_Pow_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)M_Pow_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)M_Pow_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setBase", (PyCFunction)M_Pow_setBase, METH_O, "Sets base."},
    {"setExponent", (PyCFunction)M_Pow_setExponent, METH_O, "Sets exponent."},
    {"setMul", (PyCFunction)M_Pow_setMul, METH_O, "Sets mul factor."},
    {"setAdd", (PyCFunction)M_Pow_setAdd, METH_O, "Sets add factor."},
    {"setSub", (PyCFunction)M_Pow_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)M_Pow_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle and arithmetic slots. */
static PyType_Slot M_PowType_slots[] =
{
    {Py_tp_dealloc, M_Pow_dealloc},
    {Py_tp_doc, "M_Pow objects. Power function."},
    {Py_tp_traverse, M_Pow_traverse},
    {Py_tp_clear, M_Pow_clear},
    {Py_tp_methods, M_Pow_methods},
    {Py_tp_members, M_Pow_members},
    {Py_tp_getset, M_Pow_getset},
    {Py_nb_add, M_Pow_add},
    {Py_nb_subtract, M_Pow_sub},
    {Py_nb_multiply, M_Pow_multiply},
    {Py_nb_true_divide, M_Pow_div},
    {Py_nb_inplace_add, M_Pow_inplace_add},
    {Py_nb_inplace_subtract, M_Pow_inplace_sub},
    {Py_nb_inplace_multiply, M_Pow_inplace_multiply},
    {Py_nb_inplace_true_divide, M_Pow_inplace_div},
    {Py_tp_new, M_Pow_new},
    {0, NULL}
};

/* Module-local Python type specification. */
static PyType_Spec M_PowType_spec =
{
    "_pyo.M_Pow_base",
    sizeof(M_Pow),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    M_PowType_slots
};

PyTypeObject *PyoCreateMPowType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &M_PowType_spec, NULL);
}

/* Python source references and owned native math_atan2 processor. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter b;
    AsigParameter a;
    asig_math_atan2 dsp;
} M_Atan2;

static void M_Atan2_applyB(void *context, double value, const asig_stream *source)
{
    asig_math_atan2 *self = context;
    asig_status status;
    if (source)
    {
        status = asig_math_atan2_set_b_stream(self, source);
    }
    else
    {
        status = asig_math_atan2_set_b(self, value);
    }

    if (status != ASIG_OK)
    {
        PyErr_SetString(PyExc_ValueError, "Invalid b connection.");
    }
}

static void M_Atan2_applyA(void *context, double value, const asig_stream *source)
{
    asig_math_atan2 *self = context;
    asig_status status;
    if (source)
    {
        status = asig_math_atan2_set_a_stream(self, source);
    }
    else
    {
        status = asig_math_atan2_set_a(self, value);
    }

    if (status != ASIG_OK)
    {
        PyErr_SetString(PyExc_ValueError, "Invalid a connection.");
    }
}

static void M_Atan2_compute_next_data_frame(M_Atan2 *self)
{
    asig_math_atan2_process(&self->dsp);
}

static int M_Atan2_traverse(M_Atan2 *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->b.object);
    Py_VISIT(self->b.stream);
    Py_VISIT(self->a.object);
    Py_VISIT(self->a.stream);

    return 0;
}

static int M_Atan2_clear(M_Atan2 *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_math_atan2_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->b);
    Asig_ClearParameter(&self->a);

    return 0;
}

static void M_Atan2_dealloc(M_Atan2 *self)
{
    pyo_GC_UNTRACK(self);
    M_Atan2_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *M_Atan2_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *b = NULL, *a = NULL, *mul = NULL, *add = NULL;
    M_Atan2 *self = (M_Atan2 *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(M_Atan2_compute_next_data_frame));

    /* Public constructor keyword order. */
    static char *keywords[] = {"b", "a", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "|OOOO",
        keywords,
        &b,
        &a,
        &mul,
        &add
    ))
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_math_atan2_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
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
            PyErr_SetString(PyExc_ValueError, "Unsupported math processor configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (b)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setB", b);
    }

    if (a)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setA", a);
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

static PyObject *M_Atan2_getServer(M_Atan2 *self)
{
    GET_SERVER
}

static PyObject *M_Atan2_getStream(M_Atan2 *self)
{
    GET_STREAM
}

static PyObject *M_Atan2_setMul(M_Atan2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Atan2_setAdd(M_Atan2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Atan2_setSub(M_Atan2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Atan2_setDiv(M_Atan2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Atan2_play(M_Atan2 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *M_Atan2_out(M_Atan2 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *M_Atan2_stop(M_Atan2 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *M_Atan2_multiply(M_Atan2 *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *M_Atan2_inplace_multiply(M_Atan2 *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *M_Atan2_add(M_Atan2 *self, PyObject *arg)
{
    ADD
}

static PyObject *M_Atan2_inplace_add(M_Atan2 *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *M_Atan2_sub(M_Atan2 *self, PyObject *arg)
{
    SUB
}

static PyObject *M_Atan2_inplace_sub(M_Atan2 *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *M_Atan2_div(M_Atan2 *self, PyObject *arg)
{
    DIV
}

static PyObject *M_Atan2_inplace_div(M_Atan2 *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *M_Atan2_setB(M_Atan2 *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->b, M_Atan2_applyB, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *M_Atan2_setA(M_Atan2 *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->a, M_Atan2_applyA, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *M_Atan2_getBAttribute(M_Atan2 *self, void *closure)
{
    return Asig_GetParameter(&self->b, self->dsp.b);
}

static int M_Atan2_setBAttribute(M_Atan2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete b.");

        return -1;
    }

    PyObject *result = M_Atan2_setB(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Atan2_getAAttribute(M_Atan2 *self, void *closure)
{
    return Asig_GetParameter(&self->a, self->dsp.a);
}

static int M_Atan2_setAAttribute(M_Atan2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a.");

        return -1;
    }

    PyObject *result = M_Atan2_setA(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Atan2_getMulAttribute(M_Atan2 *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int M_Atan2_setMulAttribute(M_Atan2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = M_Atan2_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Atan2_getAddAttribute(M_Atan2 *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int M_Atan2_setAddAttribute(M_Atan2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = M_Atan2_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef M_Atan2_getset[] =
{
    {"b", (getter)M_Atan2_getBAttribute, (setter)M_Atan2_setBAttribute, NULL, NULL},
    {"a", (getter)M_Atan2_getAAttribute, (setter)M_Atan2_setAAttribute, NULL, NULL},
    {"mul", (getter)M_Atan2_getMulAttribute, (setter)M_Atan2_setMulAttribute, NULL, NULL},
    {"add", (getter)M_Atan2_getAddAttribute, (setter)M_Atan2_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python lifetime references. */
static PyMemberDef M_Atan2_members[] =
{
    {"server", T_OBJECT_EX, offsetof(M_Atan2, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(M_Atan2, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Python math processor methods. */
static PyMethodDef M_Atan2_methods[] =
{
    {"getServer", (PyCFunction)M_Atan2_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)M_Atan2_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)M_Atan2_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)M_Atan2_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)M_Atan2_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setB", (PyCFunction)M_Atan2_setB, METH_O, "Sets b."},
    {"setA", (PyCFunction)M_Atan2_setA, METH_O, "Sets a."},
    {"setMul", (PyCFunction)M_Atan2_setMul, METH_O, "Sets mul factor."},
    {"setAdd", (PyCFunction)M_Atan2_setAdd, METH_O, "Sets add factor."},
    {"setSub", (PyCFunction)M_Atan2_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)M_Atan2_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle and arithmetic slots. */
static PyType_Slot M_Atan2Type_slots[] =
{
    {Py_tp_dealloc, M_Atan2_dealloc},
    {Py_tp_doc, "M_Atan2 objects. Atan2er function."},
    {Py_tp_traverse, M_Atan2_traverse},
    {Py_tp_clear, M_Atan2_clear},
    {Py_tp_methods, M_Atan2_methods},
    {Py_tp_members, M_Atan2_members},
    {Py_tp_getset, M_Atan2_getset},
    {Py_nb_add, M_Atan2_add},
    {Py_nb_subtract, M_Atan2_sub},
    {Py_nb_multiply, M_Atan2_multiply},
    {Py_nb_true_divide, M_Atan2_div},
    {Py_nb_inplace_add, M_Atan2_inplace_add},
    {Py_nb_inplace_subtract, M_Atan2_inplace_sub},
    {Py_nb_inplace_multiply, M_Atan2_inplace_multiply},
    {Py_nb_inplace_true_divide, M_Atan2_inplace_div},
    {Py_tp_new, M_Atan2_new},
    {0, NULL}
};

/* Module-local Python type specification. */
static PyType_Spec M_Atan2Type_spec =
{
    "_pyo.M_Atan2_base",
    sizeof(M_Atan2),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    M_Atan2Type_slots
};

PyTypeObject *PyoCreateMAtan2Type(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &M_Atan2Type_spec, NULL);
}

/* Python source references and owned native math_floor processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_math_floor dsp;
} M_Floor;

static void M_Floor_compute_next_data_frame(M_Floor *self)
{
    asig_math_floor_process(&self->dsp);
}

static int M_Floor_traverse(M_Floor *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);

    return 0;
}

static int M_Floor_clear(M_Floor *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_math_floor_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);

    return 0;
}

static void M_Floor_dealloc(M_Floor *self)
{
    pyo_GC_UNTRACK(self);
    M_Floor_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *M_Floor_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    M_Floor *self = (M_Floor *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(M_Floor_compute_next_data_frame));

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OO",
        keywords,
        &input,
        &mul,
        &add
    ))
    {
        Py_DECREF(self);

        return NULL;
    }

    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_math_floor_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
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
            PyErr_SetString(PyExc_ValueError, "Unsupported math processor configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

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

static PyObject *M_Floor_getServer(M_Floor *self)
{
    GET_SERVER
}

static PyObject *M_Floor_getStream(M_Floor *self)
{
    GET_STREAM
}

static PyObject *M_Floor_setMul(M_Floor *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Floor_setAdd(M_Floor *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Floor_setSub(M_Floor *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Floor_setDiv(M_Floor *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Floor_play(M_Floor *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *M_Floor_out(M_Floor *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *M_Floor_stop(M_Floor *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *M_Floor_multiply(M_Floor *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *M_Floor_inplace_multiply(M_Floor *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *M_Floor_add(M_Floor *self, PyObject *arg)
{
    ADD
}

static PyObject *M_Floor_inplace_add(M_Floor *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *M_Floor_sub(M_Floor *self, PyObject *arg)
{
    SUB
}

static PyObject *M_Floor_inplace_sub(M_Floor *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *M_Floor_div(M_Floor *self, PyObject *arg)
{
    DIV
}

static PyObject *M_Floor_inplace_div(M_Floor *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *M_Floor_getMulAttribute(M_Floor *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int M_Floor_setMulAttribute(M_Floor *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = M_Floor_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Floor_getAddAttribute(M_Floor *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int M_Floor_setAddAttribute(M_Floor *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = M_Floor_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Floor_getInputAttribute(M_Floor *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int M_Floor_setInputAttribute(M_Floor *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    Stream *stream = Asig_GetStream(value, self->dsp.base.bufsize);
    if (!stream)
    {
        return -1;
    }

    if (asig_math_floor_set_input(&self->dsp, stream->core) != ASIG_OK)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Invalid math input connection.");

        return -1;
    }

    PyObject *previous_input = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(value);
    self->input_stream = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef M_Floor_getset[] =
{
    {"input", (getter)M_Floor_getInputAttribute, (setter)M_Floor_setInputAttribute, NULL, NULL},
    {"mul", (getter)M_Floor_getMulAttribute, (setter)M_Floor_setMulAttribute, NULL, NULL},
    {"add", (getter)M_Floor_getAddAttribute, (setter)M_Floor_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python lifetime references. */
static PyMemberDef M_Floor_members[] =
{
    {"server", T_OBJECT_EX, offsetof(M_Floor, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(M_Floor, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Python math processor methods. */
static PyMethodDef M_Floor_methods[] =
{
    {"getServer", (PyCFunction)M_Floor_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)M_Floor_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)M_Floor_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)M_Floor_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"out", (PyCFunction)M_Floor_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setMul", (PyCFunction)M_Floor_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)M_Floor_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)M_Floor_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)M_Floor_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle and arithmetic slots. */
static PyType_Slot M_FloorType_slots[] =
{
    {Py_tp_dealloc, M_Floor_dealloc},
    {Py_tp_doc, "M_Floor objects. Performs sqrt function on audio samples."},
    {Py_tp_traverse, M_Floor_traverse},
    {Py_tp_clear, M_Floor_clear},
    {Py_tp_methods, M_Floor_methods},
    {Py_tp_members, M_Floor_members},
    {Py_tp_getset, M_Floor_getset},
    {Py_nb_add, M_Floor_add},
    {Py_nb_subtract, M_Floor_sub},
    {Py_nb_multiply, M_Floor_multiply},
    {Py_nb_true_divide, M_Floor_div},
    {Py_nb_inplace_add, M_Floor_inplace_add},
    {Py_nb_inplace_subtract, M_Floor_inplace_sub},
    {Py_nb_inplace_multiply, M_Floor_inplace_multiply},
    {Py_nb_inplace_true_divide, M_Floor_inplace_div},
    {Py_tp_new, M_Floor_new},
    {0, NULL}
};

/* Module-local Python type specification. */
static PyType_Spec M_FloorType_spec =
{
    "_pyo.M_Floor_base",
    sizeof(M_Floor),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    M_FloorType_slots
};

PyTypeObject *PyoCreateMFloorType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &M_FloorType_spec, NULL);
}

/* Python source references and owned native math_ceil processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_math_ceil dsp;
} M_Ceil;

static void M_Ceil_compute_next_data_frame(M_Ceil *self)
{
    asig_math_ceil_process(&self->dsp);
}

static int M_Ceil_traverse(M_Ceil *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);

    return 0;
}

static int M_Ceil_clear(M_Ceil *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_math_ceil_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);

    return 0;
}

static void M_Ceil_dealloc(M_Ceil *self)
{
    pyo_GC_UNTRACK(self);
    M_Ceil_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *M_Ceil_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    M_Ceil *self = (M_Ceil *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(M_Ceil_compute_next_data_frame));

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OO",
        keywords,
        &input,
        &mul,
        &add
    ))
    {
        Py_DECREF(self);

        return NULL;
    }

    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_math_ceil_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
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
            PyErr_SetString(PyExc_ValueError, "Unsupported math processor configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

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

static PyObject *M_Ceil_getServer(M_Ceil *self)
{
    GET_SERVER
}

static PyObject *M_Ceil_getStream(M_Ceil *self)
{
    GET_STREAM
}

static PyObject *M_Ceil_setMul(M_Ceil *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Ceil_setAdd(M_Ceil *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Ceil_setSub(M_Ceil *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Ceil_setDiv(M_Ceil *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Ceil_play(M_Ceil *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *M_Ceil_out(M_Ceil *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *M_Ceil_stop(M_Ceil *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *M_Ceil_multiply(M_Ceil *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *M_Ceil_inplace_multiply(M_Ceil *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *M_Ceil_add(M_Ceil *self, PyObject *arg)
{
    ADD
}

static PyObject *M_Ceil_inplace_add(M_Ceil *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *M_Ceil_sub(M_Ceil *self, PyObject *arg)
{
    SUB
}

static PyObject *M_Ceil_inplace_sub(M_Ceil *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *M_Ceil_div(M_Ceil *self, PyObject *arg)
{
    DIV
}

static PyObject *M_Ceil_inplace_div(M_Ceil *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *M_Ceil_getMulAttribute(M_Ceil *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int M_Ceil_setMulAttribute(M_Ceil *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = M_Ceil_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Ceil_getAddAttribute(M_Ceil *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int M_Ceil_setAddAttribute(M_Ceil *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = M_Ceil_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Ceil_getInputAttribute(M_Ceil *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int M_Ceil_setInputAttribute(M_Ceil *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    Stream *stream = Asig_GetStream(value, self->dsp.base.bufsize);
    if (!stream)
    {
        return -1;
    }

    if (asig_math_ceil_set_input(&self->dsp, stream->core) != ASIG_OK)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Invalid math input connection.");

        return -1;
    }

    PyObject *previous_input = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(value);
    self->input_stream = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef M_Ceil_getset[] =
{
    {"input", (getter)M_Ceil_getInputAttribute, (setter)M_Ceil_setInputAttribute, NULL, NULL},
    {"mul", (getter)M_Ceil_getMulAttribute, (setter)M_Ceil_setMulAttribute, NULL, NULL},
    {"add", (getter)M_Ceil_getAddAttribute, (setter)M_Ceil_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python lifetime references. */
static PyMemberDef M_Ceil_members[] =
{
    {"server", T_OBJECT_EX, offsetof(M_Ceil, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(M_Ceil, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Python math processor methods. */
static PyMethodDef M_Ceil_methods[] =
{
    {"getServer", (PyCFunction)M_Ceil_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)M_Ceil_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)M_Ceil_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)M_Ceil_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"out", (PyCFunction)M_Ceil_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setMul", (PyCFunction)M_Ceil_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)M_Ceil_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)M_Ceil_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)M_Ceil_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle and arithmetic slots. */
static PyType_Slot M_CeilType_slots[] =
{
    {Py_tp_dealloc, M_Ceil_dealloc},
    {Py_tp_doc, "M_Ceil objects. Performs ceil function on audio samples."},
    {Py_tp_traverse, M_Ceil_traverse},
    {Py_tp_clear, M_Ceil_clear},
    {Py_tp_methods, M_Ceil_methods},
    {Py_tp_members, M_Ceil_members},
    {Py_tp_getset, M_Ceil_getset},
    {Py_nb_add, M_Ceil_add},
    {Py_nb_subtract, M_Ceil_sub},
    {Py_nb_multiply, M_Ceil_multiply},
    {Py_nb_true_divide, M_Ceil_div},
    {Py_nb_inplace_add, M_Ceil_inplace_add},
    {Py_nb_inplace_subtract, M_Ceil_inplace_sub},
    {Py_nb_inplace_multiply, M_Ceil_inplace_multiply},
    {Py_nb_inplace_true_divide, M_Ceil_inplace_div},
    {Py_tp_new, M_Ceil_new},
    {0, NULL}
};

/* Module-local Python type specification. */
static PyType_Spec M_CeilType_spec =
{
    "_pyo.M_Ceil_base",
    sizeof(M_Ceil),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    M_CeilType_slots
};

PyTypeObject *PyoCreateMCeilType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &M_CeilType_spec, NULL);
}

/* Python source references and owned native math_round processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_math_round dsp;
} M_Round;

static void M_Round_compute_next_data_frame(M_Round *self)
{
    asig_math_round_process(&self->dsp);
}

static int M_Round_traverse(M_Round *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);

    return 0;
}

static int M_Round_clear(M_Round *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_math_round_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);

    return 0;
}

static void M_Round_dealloc(M_Round *self)
{
    pyo_GC_UNTRACK(self);
    M_Round_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *M_Round_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    M_Round *self = (M_Round *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(M_Round_compute_next_data_frame));

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OO",
        keywords,
        &input,
        &mul,
        &add
    ))
    {
        Py_DECREF(self);

        return NULL;
    }

    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_math_round_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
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
            PyErr_SetString(PyExc_ValueError, "Unsupported math processor configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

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

static PyObject *M_Round_getServer(M_Round *self)
{
    GET_SERVER
}

static PyObject *M_Round_getStream(M_Round *self)
{
    GET_STREAM
}

static PyObject *M_Round_setMul(M_Round *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Round_setAdd(M_Round *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Round_setSub(M_Round *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Round_setDiv(M_Round *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Round_play(M_Round *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *M_Round_out(M_Round *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *M_Round_stop(M_Round *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *M_Round_multiply(M_Round *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *M_Round_inplace_multiply(M_Round *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *M_Round_add(M_Round *self, PyObject *arg)
{
    ADD
}

static PyObject *M_Round_inplace_add(M_Round *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *M_Round_sub(M_Round *self, PyObject *arg)
{
    SUB
}

static PyObject *M_Round_inplace_sub(M_Round *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *M_Round_div(M_Round *self, PyObject *arg)
{
    DIV
}

static PyObject *M_Round_inplace_div(M_Round *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *M_Round_getMulAttribute(M_Round *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int M_Round_setMulAttribute(M_Round *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = M_Round_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Round_getAddAttribute(M_Round *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int M_Round_setAddAttribute(M_Round *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = M_Round_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Round_getInputAttribute(M_Round *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int M_Round_setInputAttribute(M_Round *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    Stream *stream = Asig_GetStream(value, self->dsp.base.bufsize);
    if (!stream)
    {
        return -1;
    }

    if (asig_math_round_set_input(&self->dsp, stream->core) != ASIG_OK)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Invalid math input connection.");

        return -1;
    }

    PyObject *previous_input = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(value);
    self->input_stream = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef M_Round_getset[] =
{
    {"input", (getter)M_Round_getInputAttribute, (setter)M_Round_setInputAttribute, NULL, NULL},
    {"mul", (getter)M_Round_getMulAttribute, (setter)M_Round_setMulAttribute, NULL, NULL},
    {"add", (getter)M_Round_getAddAttribute, (setter)M_Round_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python lifetime references. */
static PyMemberDef M_Round_members[] =
{
    {"server", T_OBJECT_EX, offsetof(M_Round, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(M_Round, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Python math processor methods. */
static PyMethodDef M_Round_methods[] =
{
    {"getServer", (PyCFunction)M_Round_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)M_Round_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)M_Round_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)M_Round_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"out", (PyCFunction)M_Round_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setMul", (PyCFunction)M_Round_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)M_Round_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)M_Round_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)M_Round_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle and arithmetic slots. */
static PyType_Slot M_RoundType_slots[] =
{
    {Py_tp_dealloc, M_Round_dealloc},
    {Py_tp_doc, "M_Round objects. Performs sqrt function on audio samples."},
    {Py_tp_traverse, M_Round_traverse},
    {Py_tp_clear, M_Round_clear},
    {Py_tp_methods, M_Round_methods},
    {Py_tp_members, M_Round_members},
    {Py_tp_getset, M_Round_getset},
    {Py_nb_add, M_Round_add},
    {Py_nb_subtract, M_Round_sub},
    {Py_nb_multiply, M_Round_multiply},
    {Py_nb_true_divide, M_Round_div},
    {Py_nb_inplace_add, M_Round_inplace_add},
    {Py_nb_inplace_subtract, M_Round_inplace_sub},
    {Py_nb_inplace_multiply, M_Round_inplace_multiply},
    {Py_nb_inplace_true_divide, M_Round_inplace_div},
    {Py_tp_new, M_Round_new},
    {0, NULL}
};

/* Module-local Python type specification. */
static PyType_Spec M_RoundType_spec =
{
    "_pyo.M_Round_base",
    sizeof(M_Round),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    M_RoundType_slots
};

PyTypeObject *PyoCreateMRoundType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &M_RoundType_spec, NULL);
}

/* Python source references and owned native math_tanh processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_math_tanh dsp;
} M_Tanh;

static void M_Tanh_compute_next_data_frame(M_Tanh *self)
{
    asig_math_tanh_process(&self->dsp);
}

static int M_Tanh_traverse(M_Tanh *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);

    return 0;
}

static int M_Tanh_clear(M_Tanh *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_math_tanh_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);

    return 0;
}

static void M_Tanh_dealloc(M_Tanh *self)
{
    pyo_GC_UNTRACK(self);
    M_Tanh_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *M_Tanh_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    M_Tanh *self = (M_Tanh *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(M_Tanh_compute_next_data_frame));

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OO",
        keywords,
        &input,
        &mul,
        &add
    ))
    {
        Py_DECREF(self);

        return NULL;
    }

    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_math_tanh_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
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
            PyErr_SetString(PyExc_ValueError, "Unsupported math processor configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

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

static PyObject *M_Tanh_getServer(M_Tanh *self)
{
    GET_SERVER
}

static PyObject *M_Tanh_getStream(M_Tanh *self)
{
    GET_STREAM
}

static PyObject *M_Tanh_setMul(M_Tanh *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Tanh_setAdd(M_Tanh *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Tanh_setSub(M_Tanh *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Tanh_setDiv(M_Tanh *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Tanh_play(M_Tanh *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *M_Tanh_out(M_Tanh *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *M_Tanh_stop(M_Tanh *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *M_Tanh_multiply(M_Tanh *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *M_Tanh_inplace_multiply(M_Tanh *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *M_Tanh_add(M_Tanh *self, PyObject *arg)
{
    ADD
}

static PyObject *M_Tanh_inplace_add(M_Tanh *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *M_Tanh_sub(M_Tanh *self, PyObject *arg)
{
    SUB
}

static PyObject *M_Tanh_inplace_sub(M_Tanh *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *M_Tanh_div(M_Tanh *self, PyObject *arg)
{
    DIV
}

static PyObject *M_Tanh_inplace_div(M_Tanh *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *M_Tanh_getMulAttribute(M_Tanh *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int M_Tanh_setMulAttribute(M_Tanh *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = M_Tanh_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Tanh_getAddAttribute(M_Tanh *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int M_Tanh_setAddAttribute(M_Tanh *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = M_Tanh_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Tanh_getInputAttribute(M_Tanh *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int M_Tanh_setInputAttribute(M_Tanh *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    Stream *stream = Asig_GetStream(value, self->dsp.base.bufsize);
    if (!stream)
    {
        return -1;
    }

    if (asig_math_tanh_set_input(&self->dsp, stream->core) != ASIG_OK)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Invalid math input connection.");

        return -1;
    }

    PyObject *previous_input = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(value);
    self->input_stream = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef M_Tanh_getset[] =
{
    {"input", (getter)M_Tanh_getInputAttribute, (setter)M_Tanh_setInputAttribute, NULL, NULL},
    {"mul", (getter)M_Tanh_getMulAttribute, (setter)M_Tanh_setMulAttribute, NULL, NULL},
    {"add", (getter)M_Tanh_getAddAttribute, (setter)M_Tanh_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python lifetime references. */
static PyMemberDef M_Tanh_members[] =
{
    {"server", T_OBJECT_EX, offsetof(M_Tanh, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(M_Tanh, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Python math processor methods. */
static PyMethodDef M_Tanh_methods[] =
{
    {"getServer", (PyCFunction)M_Tanh_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)M_Tanh_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)M_Tanh_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)M_Tanh_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"out", (PyCFunction)M_Tanh_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setMul", (PyCFunction)M_Tanh_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)M_Tanh_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)M_Tanh_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)M_Tanh_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle and arithmetic slots. */
static PyType_Slot M_TanhType_slots[] =
{
    {Py_tp_dealloc, M_Tanh_dealloc},
    {Py_tp_doc, "M_Tanh objects. Performs tanh function on audio samples."},
    {Py_tp_traverse, M_Tanh_traverse},
    {Py_tp_clear, M_Tanh_clear},
    {Py_tp_methods, M_Tanh_methods},
    {Py_tp_members, M_Tanh_members},
    {Py_tp_getset, M_Tanh_getset},
    {Py_nb_add, M_Tanh_add},
    {Py_nb_subtract, M_Tanh_sub},
    {Py_nb_multiply, M_Tanh_multiply},
    {Py_nb_true_divide, M_Tanh_div},
    {Py_nb_inplace_add, M_Tanh_inplace_add},
    {Py_nb_inplace_subtract, M_Tanh_inplace_sub},
    {Py_nb_inplace_multiply, M_Tanh_inplace_multiply},
    {Py_nb_inplace_true_divide, M_Tanh_inplace_div},
    {Py_tp_new, M_Tanh_new},
    {0, NULL}
};

/* Module-local Python type specification. */
static PyType_Spec M_TanhType_spec =
{
    "_pyo.M_Tanh_base",
    sizeof(M_Tanh),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    M_TanhType_slots
};

PyTypeObject *PyoCreateMTanhType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &M_TanhType_spec, NULL);
}

/* Python source references and owned native math_exp processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_math_exp dsp;
} M_Exp;

static void M_Exp_compute_next_data_frame(M_Exp *self)
{
    asig_math_exp_process(&self->dsp);
}

static int M_Exp_traverse(M_Exp *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);

    return 0;
}

static int M_Exp_clear(M_Exp *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_math_exp_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);

    return 0;
}

static void M_Exp_dealloc(M_Exp *self)
{
    pyo_GC_UNTRACK(self);
    M_Exp_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *M_Exp_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    M_Exp *self = (M_Exp *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(M_Exp_compute_next_data_frame));

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OO",
        keywords,
        &input,
        &mul,
        &add
    ))
    {
        Py_DECREF(self);

        return NULL;
    }

    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_math_exp_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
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
            PyErr_SetString(PyExc_ValueError, "Unsupported math processor configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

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

static PyObject *M_Exp_getServer(M_Exp *self)
{
    GET_SERVER
}

static PyObject *M_Exp_getStream(M_Exp *self)
{
    GET_STREAM
}

static PyObject *M_Exp_setMul(M_Exp *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Exp_setAdd(M_Exp *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Exp_setSub(M_Exp *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Exp_setDiv(M_Exp *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Exp_play(M_Exp *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *M_Exp_out(M_Exp *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *M_Exp_stop(M_Exp *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *M_Exp_multiply(M_Exp *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *M_Exp_inplace_multiply(M_Exp *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *M_Exp_add(M_Exp *self, PyObject *arg)
{
    ADD
}

static PyObject *M_Exp_inplace_add(M_Exp *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *M_Exp_sub(M_Exp *self, PyObject *arg)
{
    SUB
}

static PyObject *M_Exp_inplace_sub(M_Exp *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *M_Exp_div(M_Exp *self, PyObject *arg)
{
    DIV
}

static PyObject *M_Exp_inplace_div(M_Exp *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *M_Exp_getMulAttribute(M_Exp *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int M_Exp_setMulAttribute(M_Exp *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = M_Exp_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Exp_getAddAttribute(M_Exp *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int M_Exp_setAddAttribute(M_Exp *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = M_Exp_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Exp_getInputAttribute(M_Exp *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int M_Exp_setInputAttribute(M_Exp *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    Stream *stream = Asig_GetStream(value, self->dsp.base.bufsize);
    if (!stream)
    {
        return -1;
    }

    if (asig_math_exp_set_input(&self->dsp, stream->core) != ASIG_OK)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Invalid math input connection.");

        return -1;
    }

    PyObject *previous_input = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(value);
    self->input_stream = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef M_Exp_getset[] =
{
    {"input", (getter)M_Exp_getInputAttribute, (setter)M_Exp_setInputAttribute, NULL, NULL},
    {"mul", (getter)M_Exp_getMulAttribute, (setter)M_Exp_setMulAttribute, NULL, NULL},
    {"add", (getter)M_Exp_getAddAttribute, (setter)M_Exp_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python lifetime references. */
static PyMemberDef M_Exp_members[] =
{
    {"server", T_OBJECT_EX, offsetof(M_Exp, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(M_Exp, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Python math processor methods. */
static PyMethodDef M_Exp_methods[] =
{
    {"getServer", (PyCFunction)M_Exp_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)M_Exp_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)M_Exp_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)M_Exp_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"out", (PyCFunction)M_Exp_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setMul", (PyCFunction)M_Exp_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)M_Exp_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)M_Exp_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)M_Exp_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle and arithmetic slots. */
static PyType_Slot M_ExpType_slots[] =
{
    {Py_tp_dealloc, M_Exp_dealloc},
    {Py_tp_doc, "M_Exp objects. Performs exp function on audio samples."},
    {Py_tp_traverse, M_Exp_traverse},
    {Py_tp_clear, M_Exp_clear},
    {Py_tp_methods, M_Exp_methods},
    {Py_tp_members, M_Exp_members},
    {Py_tp_getset, M_Exp_getset},
    {Py_nb_add, M_Exp_add},
    {Py_nb_subtract, M_Exp_sub},
    {Py_nb_multiply, M_Exp_multiply},
    {Py_nb_true_divide, M_Exp_div},
    {Py_nb_inplace_add, M_Exp_inplace_add},
    {Py_nb_inplace_subtract, M_Exp_inplace_sub},
    {Py_nb_inplace_multiply, M_Exp_inplace_multiply},
    {Py_nb_inplace_true_divide, M_Exp_inplace_div},
    {Py_tp_new, M_Exp_new},
    {0, NULL}
};

/* Module-local Python type specification. */
static PyType_Spec M_ExpType_spec =
{
    "_pyo.M_Exp_base",
    sizeof(M_Exp),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    M_ExpType_slots
};

PyTypeObject *PyoCreateMExpType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &M_ExpType_spec, NULL);
}

/* Python source references and owned native math_div processor. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter a;
    AsigParameter b;
    asig_math_div dsp;
} M_Div;

static void M_Div_applyA(void *context, double value, const asig_stream *source)
{
    asig_math_div *self = context;
    asig_status status;
    if (source)
    {
        status = asig_math_div_set_a_stream(self, source);
    }
    else
    {
        status = asig_math_div_set_a(self, value);
    }

    if (status != ASIG_OK)
    {
        PyErr_SetString(PyExc_ValueError, "Invalid a connection.");
    }
}

static void M_Div_applyB(void *context, double value, const asig_stream *source)
{
    asig_math_div *self = context;
    asig_status status;
    if (source)
    {
        status = asig_math_div_set_b_stream(self, source);
    }
    else
    {
        status = asig_math_div_set_b(self, value);
    }

    if (status != ASIG_OK)
    {
        PyErr_SetString(PyExc_ValueError, "Invalid b connection.");
    }
}

static void M_Div_compute_next_data_frame(M_Div *self)
{
    asig_math_div_process(&self->dsp);
}

static int M_Div_traverse(M_Div *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->a.object);
    Py_VISIT(self->a.stream);
    Py_VISIT(self->b.object);
    Py_VISIT(self->b.stream);

    return 0;
}

static int M_Div_clear(M_Div *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_math_div_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->a);
    Asig_ClearParameter(&self->b);

    return 0;
}

static void M_Div_dealloc(M_Div *self)
{
    pyo_GC_UNTRACK(self);
    M_Div_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *M_Div_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *a = NULL, *b = NULL, *mul = NULL, *add = NULL;
    M_Div *self = (M_Div *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(M_Div_compute_next_data_frame));

    /* Public constructor keyword order. */
    static char *keywords[] = {"a", "b", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "|OOOO",
        keywords,
        &a,
        &b,
        &mul,
        &add
    ))
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_math_div_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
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
            PyErr_SetString(PyExc_ValueError, "Unsupported math processor configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (a)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setA", a);
    }

    if (b)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setB", b);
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

static PyObject *M_Div_getServer(M_Div *self)
{
    GET_SERVER
}

static PyObject *M_Div_getStream(M_Div *self)
{
    GET_STREAM
}

static PyObject *M_Div_setMul(M_Div *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Div_setAdd(M_Div *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Div_setSub(M_Div *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Div_setDiv(M_Div *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Div_play(M_Div *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *M_Div_out(M_Div *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *M_Div_stop(M_Div *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *M_Div_multiply(M_Div *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *M_Div_inplace_multiply(M_Div *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *M_Div_add(M_Div *self, PyObject *arg)
{
    ADD
}

static PyObject *M_Div_inplace_add(M_Div *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *M_Div_sub(M_Div *self, PyObject *arg)
{
    SUB
}

static PyObject *M_Div_inplace_sub(M_Div *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *M_Div_div(M_Div *self, PyObject *arg)
{
    DIV
}

static PyObject *M_Div_inplace_div(M_Div *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *M_Div_setA(M_Div *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->a, M_Div_applyA, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *M_Div_setB(M_Div *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->b, M_Div_applyB, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *M_Div_getAAttribute(M_Div *self, void *closure)
{
    return Asig_GetParameter(&self->a, self->dsp.a);
}

static int M_Div_setAAttribute(M_Div *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a.");

        return -1;
    }

    PyObject *result = M_Div_setA(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Div_getBAttribute(M_Div *self, void *closure)
{
    return Asig_GetParameter(&self->b, self->dsp.b);
}

static int M_Div_setBAttribute(M_Div *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete b.");

        return -1;
    }

    PyObject *result = M_Div_setB(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Div_getMulAttribute(M_Div *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int M_Div_setMulAttribute(M_Div *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = M_Div_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Div_getAddAttribute(M_Div *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int M_Div_setAddAttribute(M_Div *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = M_Div_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef M_Div_getset[] =
{
    {"a", (getter)M_Div_getAAttribute, (setter)M_Div_setAAttribute, NULL, NULL},
    {"b", (getter)M_Div_getBAttribute, (setter)M_Div_setBAttribute, NULL, NULL},
    {"mul", (getter)M_Div_getMulAttribute, (setter)M_Div_setMulAttribute, NULL, NULL},
    {"add", (getter)M_Div_getAddAttribute, (setter)M_Div_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python lifetime references. */
static PyMemberDef M_Div_members[] =
{
    {"server", T_OBJECT_EX, offsetof(M_Div, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(M_Div, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Python math processor methods. */
static PyMethodDef M_Div_methods[] =
{
    {"getServer", (PyCFunction)M_Div_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)M_Div_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)M_Div_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)M_Div_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)M_Div_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setA", (PyCFunction)M_Div_setA, METH_O, "Sets a."},
    {"setB", (PyCFunction)M_Div_setB, METH_O, "Sets b."},
    {"setMul", (PyCFunction)M_Div_setMul, METH_O, "Sets mul factor."},
    {"setAdd", (PyCFunction)M_Div_setAdd, METH_O, "Sets add factor."},
    {"setSub", (PyCFunction)M_Div_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)M_Div_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle and arithmetic slots. */
static PyType_Slot M_DivType_slots[] =
{
    {Py_tp_dealloc, M_Div_dealloc},
    {Py_tp_doc, "M_Div objects. Divide function."},
    {Py_tp_traverse, M_Div_traverse},
    {Py_tp_clear, M_Div_clear},
    {Py_tp_methods, M_Div_methods},
    {Py_tp_members, M_Div_members},
    {Py_tp_getset, M_Div_getset},
    {Py_nb_add, M_Div_add},
    {Py_nb_subtract, M_Div_sub},
    {Py_nb_multiply, M_Div_multiply},
    {Py_nb_true_divide, M_Div_div},
    {Py_nb_inplace_add, M_Div_inplace_add},
    {Py_nb_inplace_subtract, M_Div_inplace_sub},
    {Py_nb_inplace_multiply, M_Div_inplace_multiply},
    {Py_nb_inplace_true_divide, M_Div_inplace_div},
    {Py_tp_new, M_Div_new},
    {0, NULL}
};

/* Module-local Python type specification. */
static PyType_Spec M_DivType_spec =
{
    "_pyo.M_Div_base",
    sizeof(M_Div),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    M_DivType_slots
};

PyTypeObject *PyoCreateMDivType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &M_DivType_spec, NULL);
}

/* Python source references and owned native math_sub processor. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter a;
    AsigParameter b;
    asig_math_sub dsp;
} M_Sub;

static void M_Sub_applyA(void *context, double value, const asig_stream *source)
{
    asig_math_sub *self = context;
    asig_status status;
    if (source)
    {
        status = asig_math_sub_set_a_stream(self, source);
    }
    else
    {
        status = asig_math_sub_set_a(self, value);
    }

    if (status != ASIG_OK)
    {
        PyErr_SetString(PyExc_ValueError, "Invalid a connection.");
    }
}

static void M_Sub_applyB(void *context, double value, const asig_stream *source)
{
    asig_math_sub *self = context;
    asig_status status;
    if (source)
    {
        status = asig_math_sub_set_b_stream(self, source);
    }
    else
    {
        status = asig_math_sub_set_b(self, value);
    }

    if (status != ASIG_OK)
    {
        PyErr_SetString(PyExc_ValueError, "Invalid b connection.");
    }
}

static void M_Sub_compute_next_data_frame(M_Sub *self)
{
    asig_math_sub_process(&self->dsp);
}

static int M_Sub_traverse(M_Sub *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->a.object);
    Py_VISIT(self->a.stream);
    Py_VISIT(self->b.object);
    Py_VISIT(self->b.stream);

    return 0;
}

static int M_Sub_clear(M_Sub *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_math_sub_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->a);
    Asig_ClearParameter(&self->b);

    return 0;
}

static void M_Sub_dealloc(M_Sub *self)
{
    pyo_GC_UNTRACK(self);
    M_Sub_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *M_Sub_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *a = NULL, *b = NULL, *mul = NULL, *add = NULL;
    M_Sub *self = (M_Sub *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(M_Sub_compute_next_data_frame));

    /* Public constructor keyword order. */
    static char *keywords[] = {"a", "b", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "|OOOO",
        keywords,
        &a,
        &b,
        &mul,
        &add
    ))
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_math_sub_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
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
            PyErr_SetString(PyExc_ValueError, "Unsupported math processor configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (a)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setA", a);
    }

    if (b)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setB", b);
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

static PyObject *M_Sub_getServer(M_Sub *self)
{
    GET_SERVER
}

static PyObject *M_Sub_getStream(M_Sub *self)
{
    GET_STREAM
}

static PyObject *M_Sub_setMul(M_Sub *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Sub_setAdd(M_Sub *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Sub_setSub(M_Sub *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *M_Sub_setDiv(M_Sub *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *M_Sub_play(M_Sub *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *M_Sub_out(M_Sub *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *M_Sub_stop(M_Sub *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *M_Sub_multiply(M_Sub *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *M_Sub_inplace_multiply(M_Sub *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *M_Sub_add(M_Sub *self, PyObject *arg)
{
    ADD
}

static PyObject *M_Sub_inplace_add(M_Sub *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *M_Sub_sub(M_Sub *self, PyObject *arg)
{
    SUB
}

static PyObject *M_Sub_inplace_sub(M_Sub *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *M_Sub_div(M_Sub *self, PyObject *arg)
{
    DIV
}

static PyObject *M_Sub_inplace_div(M_Sub *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *M_Sub_setA(M_Sub *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->a, M_Sub_applyA, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *M_Sub_setB(M_Sub *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->b, M_Sub_applyB, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *M_Sub_getAAttribute(M_Sub *self, void *closure)
{
    return Asig_GetParameter(&self->a, self->dsp.a);
}

static int M_Sub_setAAttribute(M_Sub *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a.");

        return -1;
    }

    PyObject *result = M_Sub_setA(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Sub_getBAttribute(M_Sub *self, void *closure)
{
    return Asig_GetParameter(&self->b, self->dsp.b);
}

static int M_Sub_setBAttribute(M_Sub *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete b.");

        return -1;
    }

    PyObject *result = M_Sub_setB(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Sub_getMulAttribute(M_Sub *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int M_Sub_setMulAttribute(M_Sub *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = M_Sub_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *M_Sub_getAddAttribute(M_Sub *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int M_Sub_setAddAttribute(M_Sub *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = M_Sub_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef M_Sub_getset[] =
{
    {"a", (getter)M_Sub_getAAttribute, (setter)M_Sub_setAAttribute, NULL, NULL},
    {"b", (getter)M_Sub_getBAttribute, (setter)M_Sub_setBAttribute, NULL, NULL},
    {"mul", (getter)M_Sub_getMulAttribute, (setter)M_Sub_setMulAttribute, NULL, NULL},
    {"add", (getter)M_Sub_getAddAttribute, (setter)M_Sub_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python lifetime references. */
static PyMemberDef M_Sub_members[] =
{
    {"server", T_OBJECT_EX, offsetof(M_Sub, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(M_Sub, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Python math processor methods. */
static PyMethodDef M_Sub_methods[] =
{
    {"getServer", (PyCFunction)M_Sub_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)M_Sub_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)M_Sub_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)M_Sub_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)M_Sub_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setA", (PyCFunction)M_Sub_setA, METH_O, "Sets a."},
    {"setB", (PyCFunction)M_Sub_setB, METH_O, "Sets b."},
    {"setMul", (PyCFunction)M_Sub_setMul, METH_O, "Sets mul factor."},
    {"setAdd", (PyCFunction)M_Sub_setAdd, METH_O, "Sets add factor."},
    {"setSub", (PyCFunction)M_Sub_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)M_Sub_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle and arithmetic slots. */
static PyType_Slot M_SubType_slots[] =
{
    {Py_tp_dealloc, M_Sub_dealloc},
    {Py_tp_doc, "M_Sub objects. Substract function."},
    {Py_tp_traverse, M_Sub_traverse},
    {Py_tp_clear, M_Sub_clear},
    {Py_tp_methods, M_Sub_methods},
    {Py_tp_members, M_Sub_members},
    {Py_tp_getset, M_Sub_getset},
    {Py_nb_add, M_Sub_add},
    {Py_nb_subtract, M_Sub_sub},
    {Py_nb_multiply, M_Sub_multiply},
    {Py_nb_true_divide, M_Sub_div},
    {Py_nb_inplace_add, M_Sub_inplace_add},
    {Py_nb_inplace_subtract, M_Sub_inplace_sub},
    {Py_nb_inplace_multiply, M_Sub_inplace_multiply},
    {Py_nb_inplace_true_divide, M_Sub_inplace_div},
    {Py_tp_new, M_Sub_new},
    {0, NULL}
};

/* Module-local Python type specification. */
static PyType_Spec M_SubType_spec =
{
    "_pyo.M_Sub_base",
    sizeof(M_Sub),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    M_SubType_slots
};

PyTypeObject *PyoCreateMSubType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &M_SubType_spec, NULL);
}
