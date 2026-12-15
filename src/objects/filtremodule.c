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

#include <limits.h>

/* Translate native configuration/connection failures into binding exceptions. */
static int filter_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid filter configuration or connection.");
    }

    return -1;
}

/* Convert integer configuration without silently narrowing Python integers. */
static int filter_int(PyObject *value, int *result)
{
    long long number = PyLong_AsLongLong(value);
    if (PyErr_Occurred())
    {
        return -1;
    }

    if (number < INT_MIN || number > INT_MAX)
    {
        PyErr_SetString(PyExc_ValueError, "Filter integer is outside the native range.");

        return -1;
    }

    *result = (int)number;

    return 0;
}

/* Prepare a retained audio source without changing the receiving native connection. */
static int filter_input(AsigParameter *reference, PyObject *object, int frames)
{
    reference->stream = Asig_GetStream(object, frames);
    if (!reference->stream)
    {
        return -1;
    }

    reference->object = Py_NewRef(object);

    return 0;
}

/* Python source owners and concrete native Biquad state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter freq;
    AsigParameter q;
    asig_biquad dsp;
} Biquad;

static void Biquad_compute(Biquad *self)
{
    asig_biquad_process(&self->dsp);
}

static int Biquad_traverse(Biquad *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->q.object);
    Py_VISIT(self->q.stream);

    return 0;
}

static int Biquad_clear(Biquad *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_biquad_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->q);
    Py_CLEAR(self->server);

    return 0;
}

static void Biquad_dealloc(Biquad *self)
{
    pyo_GC_UNTRACK(self);
    Biquad_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Biquad_getServer(Biquad *self)
{
    GET_SERVER
}

static PyObject *Biquad_getStream(Biquad *self)
{
    GET_STREAM
}

static PyObject *Biquad_play(Biquad *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Biquad_stop(Biquad *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Biquad_setMul(Biquad *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Biquad_setAdd(Biquad *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Biquad_setDiv(Biquad *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Biquad_setSub(Biquad *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Biquad_multiply(Biquad *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Biquad_add(Biquad *self, PyObject *arg)
{
    ADD
}

static PyObject *Biquad_sub(Biquad *self, PyObject *arg)
{
    SUB
}

static PyObject *Biquad_div(Biquad *self, PyObject *arg)
{
    DIV
}

static PyObject *Biquad_inplace_multiply(Biquad *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Biquad_inplace_add(Biquad *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Biquad_inplace_sub(Biquad *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Biquad_inplace_div(Biquad *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Biquad_get_mul(Biquad *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Biquad_set_mul(Biquad *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Biquad_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Biquad_get_add(Biquad *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Biquad_set_add(Biquad *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Biquad_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Biquad_out(Biquad *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Biquad_apply_freq(void *object, double value, const asig_stream *source)
{
    filter_error(asig_biquad_set_freq(object, value, source));
}

static PyObject *Biquad_setFreq(Biquad *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, Biquad_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Biquad_get_freq(Biquad *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int Biquad_set_freq(Biquad *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = Biquad_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Biquad_apply_q(void *object, double value, const asig_stream *source)
{
    filter_error(asig_biquad_set_q(object, value, source));
}

static PyObject *Biquad_setQ(Biquad *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->q, Biquad_apply_q, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Biquad_get_q(Biquad *self, void *closure)
{
    return Asig_GetParameter(&self->q, self->dsp.q);
}

static int Biquad_set_q(Biquad *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete q.");

        return -1;
    }

    PyObject *result = Biquad_setQ(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Biquad_get_input(Biquad *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int Biquad_set_input(Biquad *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_biquad_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *Biquad_setInput(Biquad *self, PyObject *arg)
{
    if (Biquad_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Biquad_setType(Biquad *self, PyObject *arg)
{
    int value;
    if (filter_int(arg, &value) < 0 || filter_error(asig_biquad_set_type(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Biquad_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *freq = NULL;
    PyObject *q = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    int filtertype = 0;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq", "q", "type", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOiOO",
        keywords,
        &input,
        &freq,
        &q,
        &filtertype,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Biquad *self = (Biquad *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_biquad_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        filtertype,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Biquad_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (q)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setQ", q);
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

/* Native-backed properties and immutable binding identities for Biquad. */
static PyGetSetDef Biquad_getset[] = {
    {"input", (getter)Biquad_get_input, (setter)Biquad_set_input, NULL, NULL},
    {"freq", (getter)Biquad_get_freq, (setter)Biquad_set_freq, NULL, NULL},
    {"q", (getter)Biquad_get_q, (setter)Biquad_set_q, NULL, NULL},
    {"mul", (getter)Biquad_get_mul, (setter)Biquad_set_mul, NULL, NULL},
    {"add", (getter)Biquad_get_add, (setter)Biquad_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Biquad. */
static PyMemberDef Biquad_members[] = {
    {"server", T_OBJECT_EX, offsetof(Biquad, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Biquad, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Biquad. */
static PyMethodDef Biquad_methods[] = {
    {"getServer", (PyCFunction)Biquad_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Biquad_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Biquad_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Biquad_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Biquad_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Biquad_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Biquad_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)Biquad_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)Biquad_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)Biquad_setInput, METH_O, "setInput."},
    {"setFreq", (PyCFunction)Biquad_setFreq, METH_O, "setFreq."},
    {"setQ", (PyCFunction)Biquad_setQ, METH_O, "setQ."},
    {"setType", (PyCFunction)Biquad_setType, METH_O, "setType."},
    {NULL}
};

/* Python heap type slots for Biquad. */
static PyType_Slot BiquadType_slots[] = {
    {Py_tp_doc, "Biquad objects. Generates a biquadratic filter."},
    {Py_tp_dealloc, Biquad_dealloc},
    {Py_tp_traverse, Biquad_traverse},
    {Py_tp_clear, Biquad_clear},
    {Py_tp_methods, Biquad_methods},
    {Py_tp_members, Biquad_members},
    {Py_tp_getset, Biquad_getset},
    {Py_tp_new, Biquad_new},
    {Py_nb_multiply, Biquad_multiply},
    {Py_nb_add, Biquad_add},
    {Py_nb_subtract, Biquad_sub},
    {Py_nb_true_divide, Biquad_div},
    {Py_nb_inplace_multiply, Biquad_inplace_multiply},
    {Py_nb_inplace_add, Biquad_inplace_add},
    {Py_nb_inplace_subtract, Biquad_inplace_sub},
    {Py_nb_inplace_true_divide, Biquad_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Biquad. */
static PyType_Spec BiquadType_spec = {
    "_pyo.Biquad_base", sizeof(Biquad), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, BiquadType_slots
};

PyTypeObject *PyoCreateBiquadType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &BiquadType_spec, NULL);
}

/* Python source owners and concrete native Biquadx state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter freq;
    AsigParameter q;
    asig_biquadx dsp;
} Biquadx;

static void Biquadx_compute(Biquadx *self)
{
    asig_biquadx_process(&self->dsp);
}

static int Biquadx_traverse(Biquadx *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->q.object);
    Py_VISIT(self->q.stream);

    return 0;
}

static int Biquadx_clear(Biquadx *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_biquadx_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->q);
    Py_CLEAR(self->server);

    return 0;
}

static void Biquadx_dealloc(Biquadx *self)
{
    pyo_GC_UNTRACK(self);
    Biquadx_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Biquadx_getServer(Biquadx *self)
{
    GET_SERVER
}

static PyObject *Biquadx_getStream(Biquadx *self)
{
    GET_STREAM
}

static PyObject *Biquadx_play(Biquadx *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Biquadx_stop(Biquadx *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Biquadx_setMul(Biquadx *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Biquadx_setAdd(Biquadx *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Biquadx_setDiv(Biquadx *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Biquadx_setSub(Biquadx *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Biquadx_multiply(Biquadx *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Biquadx_add(Biquadx *self, PyObject *arg)
{
    ADD
}

static PyObject *Biquadx_sub(Biquadx *self, PyObject *arg)
{
    SUB
}

static PyObject *Biquadx_div(Biquadx *self, PyObject *arg)
{
    DIV
}

static PyObject *Biquadx_inplace_multiply(Biquadx *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Biquadx_inplace_add(Biquadx *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Biquadx_inplace_sub(Biquadx *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Biquadx_inplace_div(Biquadx *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Biquadx_get_mul(Biquadx *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Biquadx_set_mul(Biquadx *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Biquadx_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Biquadx_get_add(Biquadx *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Biquadx_set_add(Biquadx *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Biquadx_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Biquadx_out(Biquadx *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Biquadx_apply_freq(void *object, double value, const asig_stream *source)
{
    filter_error(asig_biquadx_set_freq(object, value, source));
}

static PyObject *Biquadx_setFreq(Biquadx *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, Biquadx_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Biquadx_get_freq(Biquadx *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int Biquadx_set_freq(Biquadx *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = Biquadx_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Biquadx_apply_q(void *object, double value, const asig_stream *source)
{
    filter_error(asig_biquadx_set_q(object, value, source));
}

static PyObject *Biquadx_setQ(Biquadx *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->q, Biquadx_apply_q, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Biquadx_get_q(Biquadx *self, void *closure)
{
    return Asig_GetParameter(&self->q, self->dsp.q);
}

static int Biquadx_set_q(Biquadx *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete q.");

        return -1;
    }

    PyObject *result = Biquadx_setQ(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Biquadx_get_input(Biquadx *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int Biquadx_set_input(Biquadx *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_biquadx_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *Biquadx_setInput(Biquadx *self, PyObject *arg)
{
    if (Biquadx_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Biquadx_setType(Biquadx *self, PyObject *arg)
{
    int value;
    if (filter_int(arg, &value) < 0 || filter_error(asig_biquadx_set_type(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Biquadx_setStages(Biquadx *self, PyObject *arg)
{
    int value;
    if (filter_int(arg, &value) < 0 || filter_error(asig_biquadx_set_stages(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Biquadx_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *freq = NULL;
    PyObject *q = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    int filtertype = 0;
    int stages = 4;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq", "q", "type", "stages", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOiiOO",
        keywords,
        &input,
        &freq,
        &q,
        &filtertype,
        &stages,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Biquadx *self = (Biquadx *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_biquadx_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        filtertype,
        stages,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Biquadx_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (q)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setQ", q);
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

/* Native-backed properties and immutable binding identities for Biquadx. */
static PyGetSetDef Biquadx_getset[] = {
    {"input", (getter)Biquadx_get_input, (setter)Biquadx_set_input, NULL, NULL},
    {"freq", (getter)Biquadx_get_freq, (setter)Biquadx_set_freq, NULL, NULL},
    {"q", (getter)Biquadx_get_q, (setter)Biquadx_set_q, NULL, NULL},
    {"mul", (getter)Biquadx_get_mul, (setter)Biquadx_set_mul, NULL, NULL},
    {"add", (getter)Biquadx_get_add, (setter)Biquadx_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Biquadx. */
static PyMemberDef Biquadx_members[] = {
    {"server", T_OBJECT_EX, offsetof(Biquadx, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Biquadx, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Biquadx. */
static PyMethodDef Biquadx_methods[] = {
    {"getServer", (PyCFunction)Biquadx_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Biquadx_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Biquadx_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Biquadx_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Biquadx_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Biquadx_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Biquadx_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)Biquadx_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)Biquadx_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)Biquadx_setInput, METH_O, "setInput."},
    {"setFreq", (PyCFunction)Biquadx_setFreq, METH_O, "setFreq."},
    {"setQ", (PyCFunction)Biquadx_setQ, METH_O, "setQ."},
    {"setType", (PyCFunction)Biquadx_setType, METH_O, "setType."},
    {"setStages", (PyCFunction)Biquadx_setStages, METH_O, "setStages."},
    {NULL}
};

/* Python heap type slots for Biquadx. */
static PyType_Slot BiquadxType_slots[] = {
    {Py_tp_doc, "Biquadx objects. Generates a biquadratic filter."},
    {Py_tp_dealloc, Biquadx_dealloc},
    {Py_tp_traverse, Biquadx_traverse},
    {Py_tp_clear, Biquadx_clear},
    {Py_tp_methods, Biquadx_methods},
    {Py_tp_members, Biquadx_members},
    {Py_tp_getset, Biquadx_getset},
    {Py_tp_new, Biquadx_new},
    {Py_nb_multiply, Biquadx_multiply},
    {Py_nb_add, Biquadx_add},
    {Py_nb_subtract, Biquadx_sub},
    {Py_nb_true_divide, Biquadx_div},
    {Py_nb_inplace_multiply, Biquadx_inplace_multiply},
    {Py_nb_inplace_add, Biquadx_inplace_add},
    {Py_nb_inplace_subtract, Biquadx_inplace_sub},
    {Py_nb_inplace_true_divide, Biquadx_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Biquadx. */
static PyType_Spec BiquadxType_spec = {
    "_pyo.Biquadx_base", sizeof(Biquadx), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, BiquadxType_slots
};

PyTypeObject *PyoCreateBiquadxType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &BiquadxType_spec, NULL);
}

/* Python source owners and concrete native Biquada state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter b0;
    AsigParameter b1;
    AsigParameter b2;
    AsigParameter a0;
    AsigParameter a1;
    AsigParameter a2;
    asig_biquada dsp;
} Biquada;

static void Biquada_compute(Biquada *self)
{
    asig_biquada_process(&self->dsp);
}

static int Biquada_traverse(Biquada *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->b0.object);
    Py_VISIT(self->b0.stream);
    Py_VISIT(self->b1.object);
    Py_VISIT(self->b1.stream);
    Py_VISIT(self->b2.object);
    Py_VISIT(self->b2.stream);
    Py_VISIT(self->a0.object);
    Py_VISIT(self->a0.stream);
    Py_VISIT(self->a1.object);
    Py_VISIT(self->a1.stream);
    Py_VISIT(self->a2.object);
    Py_VISIT(self->a2.stream);

    return 0;
}

static int Biquada_clear(Biquada *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_biquada_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->b0);
    Asig_ClearParameter(&self->b1);
    Asig_ClearParameter(&self->b2);
    Asig_ClearParameter(&self->a0);
    Asig_ClearParameter(&self->a1);
    Asig_ClearParameter(&self->a2);
    Py_CLEAR(self->server);

    return 0;
}

static void Biquada_dealloc(Biquada *self)
{
    pyo_GC_UNTRACK(self);
    Biquada_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Biquada_getServer(Biquada *self)
{
    GET_SERVER
}

static PyObject *Biquada_getStream(Biquada *self)
{
    GET_STREAM
}

static PyObject *Biquada_play(Biquada *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Biquada_stop(Biquada *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Biquada_setMul(Biquada *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Biquada_setAdd(Biquada *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Biquada_setDiv(Biquada *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Biquada_setSub(Biquada *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Biquada_multiply(Biquada *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Biquada_add(Biquada *self, PyObject *arg)
{
    ADD
}

static PyObject *Biquada_sub(Biquada *self, PyObject *arg)
{
    SUB
}

static PyObject *Biquada_div(Biquada *self, PyObject *arg)
{
    DIV
}

static PyObject *Biquada_inplace_multiply(Biquada *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Biquada_inplace_add(Biquada *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Biquada_inplace_sub(Biquada *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Biquada_inplace_div(Biquada *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Biquada_get_mul(Biquada *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Biquada_set_mul(Biquada *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Biquada_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Biquada_get_add(Biquada *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Biquada_set_add(Biquada *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Biquada_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Biquada_out(Biquada *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Biquada_get_input(Biquada *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int Biquada_set_input(Biquada *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_biquada_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *Biquada_setInput(Biquada *self, PyObject *arg)
{
    if (Biquada_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Biquada_get_b0(Biquada *self, void *closure)
{
    return Py_NewRef(self->b0.object);
}

static int Biquada_set_b0(Biquada *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete b0.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_biquada_set_b0(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->b0);
    self->b0 = replacement;

    return 0;
}

static PyObject *Biquada_setB0(Biquada *self, PyObject *arg)
{
    if (Biquada_set_b0(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Biquada_get_b1(Biquada *self, void *closure)
{
    return Py_NewRef(self->b1.object);
}

static int Biquada_set_b1(Biquada *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete b1.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_biquada_set_b1(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->b1);
    self->b1 = replacement;

    return 0;
}

static PyObject *Biquada_setB1(Biquada *self, PyObject *arg)
{
    if (Biquada_set_b1(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Biquada_get_b2(Biquada *self, void *closure)
{
    return Py_NewRef(self->b2.object);
}

static int Biquada_set_b2(Biquada *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete b2.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_biquada_set_b2(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->b2);
    self->b2 = replacement;

    return 0;
}

static PyObject *Biquada_setB2(Biquada *self, PyObject *arg)
{
    if (Biquada_set_b2(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Biquada_get_a0(Biquada *self, void *closure)
{
    return Py_NewRef(self->a0.object);
}

static int Biquada_set_a0(Biquada *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a0.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_biquada_set_a0(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->a0);
    self->a0 = replacement;

    return 0;
}

static PyObject *Biquada_setA0(Biquada *self, PyObject *arg)
{
    if (Biquada_set_a0(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Biquada_get_a1(Biquada *self, void *closure)
{
    return Py_NewRef(self->a1.object);
}

static int Biquada_set_a1(Biquada *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a1.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_biquada_set_a1(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->a1);
    self->a1 = replacement;

    return 0;
}

static PyObject *Biquada_setA1(Biquada *self, PyObject *arg)
{
    if (Biquada_set_a1(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Biquada_get_a2(Biquada *self, void *closure)
{
    return Py_NewRef(self->a2.object);
}

static int Biquada_set_a2(Biquada *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a2.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_biquada_set_a2(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->a2);
    self->a2 = replacement;

    return 0;
}

static PyObject *Biquada_setA2(Biquada *self, PyObject *arg)
{
    if (Biquada_set_a2(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Biquada_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *b0 = NULL;
    PyObject *b1 = NULL;
    PyObject *b2 = NULL;
    PyObject *a0 = NULL;
    PyObject *a1 = NULL;
    PyObject *a2 = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "b0", "b1", "b2", "a0", "a1", "a2", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OOOOOOOOO",
        keywords,
        &input,
        &b0,
        &b1,
        &b2,
        &a0,
        &a1,
        &a2,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Biquada *self = (Biquada *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0 ||
        filter_input(&self->b0, b0, frames) < 0 ||
        filter_input(&self->b1, b1, frames) < 0 ||
        filter_input(&self->b2, b2, frames) < 0 ||
        filter_input(&self->a0, a0, frames) < 0 ||
        filter_input(&self->a1, a1, frames) < 0 ||
        filter_input(&self->a2, a2, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_biquada_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        self->b0.stream->core,
        self->b1.stream->core,
        self->b2.stream->core,
        self->a0.stream->core,
        self->a1.stream->core,
        self->a2.stream->core,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Biquada_compute));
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

/* Native-backed properties and immutable binding identities for Biquada. */
static PyGetSetDef Biquada_getset[] = {
    {"input", (getter)Biquada_get_input, (setter)Biquada_set_input, NULL, NULL},
    {"b0", (getter)Biquada_get_b0, (setter)Biquada_set_b0, NULL, NULL},
    {"b1", (getter)Biquada_get_b1, (setter)Biquada_set_b1, NULL, NULL},
    {"b2", (getter)Biquada_get_b2, (setter)Biquada_set_b2, NULL, NULL},
    {"a0", (getter)Biquada_get_a0, (setter)Biquada_set_a0, NULL, NULL},
    {"a1", (getter)Biquada_get_a1, (setter)Biquada_set_a1, NULL, NULL},
    {"a2", (getter)Biquada_get_a2, (setter)Biquada_set_a2, NULL, NULL},
    {"mul", (getter)Biquada_get_mul, (setter)Biquada_set_mul, NULL, NULL},
    {"add", (getter)Biquada_get_add, (setter)Biquada_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Biquada. */
static PyMemberDef Biquada_members[] = {
    {"server", T_OBJECT_EX, offsetof(Biquada, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Biquada, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Biquada. */
static PyMethodDef Biquada_methods[] = {
    {"getServer", (PyCFunction)Biquada_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Biquada_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Biquada_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Biquada_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Biquada_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Biquada_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Biquada_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)Biquada_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)Biquada_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)Biquada_setInput, METH_O, "setInput."},
    {"setB0", (PyCFunction)Biquada_setB0, METH_O, "setB0."},
    {"setB1", (PyCFunction)Biquada_setB1, METH_O, "setB1."},
    {"setB2", (PyCFunction)Biquada_setB2, METH_O, "setB2."},
    {"setA0", (PyCFunction)Biquada_setA0, METH_O, "setA0."},
    {"setA1", (PyCFunction)Biquada_setA1, METH_O, "setA1."},
    {"setA2", (PyCFunction)Biquada_setA2, METH_O, "setA2."},
    {NULL}
};

/* Python heap type slots for Biquada. */
static PyType_Slot BiquadaType_slots[] = {
    {Py_tp_doc, "Biquada objects. Generates a biquadratic filter with direct coefficient control."},
    {Py_tp_dealloc, Biquada_dealloc},
    {Py_tp_traverse, Biquada_traverse},
    {Py_tp_clear, Biquada_clear},
    {Py_tp_methods, Biquada_methods},
    {Py_tp_members, Biquada_members},
    {Py_tp_getset, Biquada_getset},
    {Py_tp_new, Biquada_new},
    {Py_nb_multiply, Biquada_multiply},
    {Py_nb_add, Biquada_add},
    {Py_nb_subtract, Biquada_sub},
    {Py_nb_true_divide, Biquada_div},
    {Py_nb_inplace_multiply, Biquada_inplace_multiply},
    {Py_nb_inplace_add, Biquada_inplace_add},
    {Py_nb_inplace_subtract, Biquada_inplace_sub},
    {Py_nb_inplace_true_divide, Biquada_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Biquada. */
static PyType_Spec BiquadaType_spec = {
    "_pyo.Biquada_base", sizeof(Biquada), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, BiquadaType_slots
};

PyTypeObject *PyoCreateBiquadaType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &BiquadaType_spec, NULL);
}

/* Python source owners and concrete native EQ state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter freq;
    AsigParameter q;
    AsigParameter boost;
    asig_eq dsp;
} EQ;

static void EQ_compute(EQ *self)
{
    asig_eq_process(&self->dsp);
}

static int EQ_traverse(EQ *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->q.object);
    Py_VISIT(self->q.stream);
    Py_VISIT(self->boost.object);
    Py_VISIT(self->boost.stream);

    return 0;
}

static int EQ_clear(EQ *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_eq_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->q);
    Asig_ClearParameter(&self->boost);
    Py_CLEAR(self->server);

    return 0;
}

static void EQ_dealloc(EQ *self)
{
    pyo_GC_UNTRACK(self);
    EQ_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *EQ_getServer(EQ *self)
{
    GET_SERVER
}

static PyObject *EQ_getStream(EQ *self)
{
    GET_STREAM
}

static PyObject *EQ_play(EQ *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *EQ_stop(EQ *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *EQ_setMul(EQ *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *EQ_setAdd(EQ *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *EQ_setDiv(EQ *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *EQ_setSub(EQ *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *EQ_multiply(EQ *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *EQ_add(EQ *self, PyObject *arg)
{
    ADD
}

static PyObject *EQ_sub(EQ *self, PyObject *arg)
{
    SUB
}

static PyObject *EQ_div(EQ *self, PyObject *arg)
{
    DIV
}

static PyObject *EQ_inplace_multiply(EQ *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *EQ_inplace_add(EQ *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *EQ_inplace_sub(EQ *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *EQ_inplace_div(EQ *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *EQ_get_mul(EQ *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int EQ_set_mul(EQ *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = EQ_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *EQ_get_add(EQ *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int EQ_set_add(EQ *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = EQ_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *EQ_out(EQ *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void EQ_apply_freq(void *object, double value, const asig_stream *source)
{
    filter_error(asig_eq_set_freq(object, value, source));
}

static PyObject *EQ_setFreq(EQ *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, EQ_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *EQ_get_freq(EQ *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int EQ_set_freq(EQ *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = EQ_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void EQ_apply_q(void *object, double value, const asig_stream *source)
{
    filter_error(asig_eq_set_q(object, value, source));
}

static PyObject *EQ_setQ(EQ *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->q, EQ_apply_q, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *EQ_get_q(EQ *self, void *closure)
{
    return Asig_GetParameter(&self->q, self->dsp.q);
}

static int EQ_set_q(EQ *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete q.");

        return -1;
    }

    PyObject *result = EQ_setQ(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void EQ_apply_boost(void *object, double value, const asig_stream *source)
{
    filter_error(asig_eq_set_boost(object, value, source));
}

static PyObject *EQ_setBoost(EQ *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->boost, EQ_apply_boost, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *EQ_get_boost(EQ *self, void *closure)
{
    return Asig_GetParameter(&self->boost, self->dsp.boost);
}

static int EQ_set_boost(EQ *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete boost.");

        return -1;
    }

    PyObject *result = EQ_setBoost(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *EQ_get_input(EQ *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int EQ_set_input(EQ *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_eq_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *EQ_setInput(EQ *self, PyObject *arg)
{
    if (EQ_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *EQ_setType(EQ *self, PyObject *arg)
{
    int value;
    if (filter_int(arg, &value) < 0 || filter_error(asig_eq_set_type(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *EQ_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *freq = NULL;
    PyObject *q = NULL;
    PyObject *boost = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    int filtertype = 0;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq", "q", "boost", "type", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOiOO",
        keywords,
        &input,
        &freq,
        &q,
        &boost,
        &filtertype,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    EQ *self = (EQ *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_eq_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        filtertype,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(EQ_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (q)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setQ", q);
    }

    if (boost)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setBoost", boost);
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

/* Native-backed properties and immutable binding identities for EQ. */
static PyGetSetDef EQ_getset[] = {
    {"input", (getter)EQ_get_input, (setter)EQ_set_input, NULL, NULL},
    {"freq", (getter)EQ_get_freq, (setter)EQ_set_freq, NULL, NULL},
    {"q", (getter)EQ_get_q, (setter)EQ_set_q, NULL, NULL},
    {"boost", (getter)EQ_get_boost, (setter)EQ_set_boost, NULL, NULL},
    {"mul", (getter)EQ_get_mul, (setter)EQ_set_mul, NULL, NULL},
    {"add", (getter)EQ_get_add, (setter)EQ_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for EQ. */
static PyMemberDef EQ_members[] = {
    {"server", T_OBJECT_EX, offsetof(EQ, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(EQ, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for EQ. */
static PyMethodDef EQ_methods[] = {
    {"getServer", (PyCFunction)EQ_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)EQ_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)EQ_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)EQ_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)EQ_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)EQ_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)EQ_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)EQ_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)EQ_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)EQ_setInput, METH_O, "setInput."},
    {"setFreq", (PyCFunction)EQ_setFreq, METH_O, "setFreq."},
    {"setQ", (PyCFunction)EQ_setQ, METH_O, "setQ."},
    {"setBoost", (PyCFunction)EQ_setBoost, METH_O, "setBoost."},
    {"setType", (PyCFunction)EQ_setType, METH_O, "setType."},
    {NULL}
};

/* Python heap type slots for EQ. */
static PyType_Slot EQType_slots[] = {
    {Py_tp_doc, "EQ objects. Generates a biquadratic filter."},
    {Py_tp_dealloc, EQ_dealloc},
    {Py_tp_traverse, EQ_traverse},
    {Py_tp_clear, EQ_clear},
    {Py_tp_methods, EQ_methods},
    {Py_tp_members, EQ_members},
    {Py_tp_getset, EQ_getset},
    {Py_tp_new, EQ_new},
    {Py_nb_multiply, EQ_multiply},
    {Py_nb_add, EQ_add},
    {Py_nb_subtract, EQ_sub},
    {Py_nb_true_divide, EQ_div},
    {Py_nb_inplace_multiply, EQ_inplace_multiply},
    {Py_nb_inplace_add, EQ_inplace_add},
    {Py_nb_inplace_subtract, EQ_inplace_sub},
    {Py_nb_inplace_true_divide, EQ_inplace_div},
    {0, NULL}
};

/* Python heap type specification for EQ. */
static PyType_Spec EQType_spec = {
    "_pyo.EQ_base", sizeof(EQ), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, EQType_slots
};

PyTypeObject *PyoCreateEQType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &EQType_spec, NULL);
}

/* Python source owners and concrete native Port state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter risetime;
    AsigParameter falltime;
    asig_port dsp;
} Port;

static void Port_compute(Port *self)
{
    asig_port_process(&self->dsp);
}

static int Port_traverse(Port *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->risetime.object);
    Py_VISIT(self->risetime.stream);
    Py_VISIT(self->falltime.object);
    Py_VISIT(self->falltime.stream);

    return 0;
}

static int Port_clear(Port *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_port_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->risetime);
    Asig_ClearParameter(&self->falltime);
    Py_CLEAR(self->server);

    return 0;
}

static void Port_dealloc(Port *self)
{
    pyo_GC_UNTRACK(self);
    Port_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Port_getServer(Port *self)
{
    GET_SERVER
}

static PyObject *Port_getStream(Port *self)
{
    GET_STREAM
}

static PyObject *Port_play(Port *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Port_stop(Port *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Port_setMul(Port *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Port_setAdd(Port *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Port_setDiv(Port *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Port_setSub(Port *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Port_multiply(Port *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Port_add(Port *self, PyObject *arg)
{
    ADD
}

static PyObject *Port_sub(Port *self, PyObject *arg)
{
    SUB
}

static PyObject *Port_div(Port *self, PyObject *arg)
{
    DIV
}

static PyObject *Port_inplace_multiply(Port *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Port_inplace_add(Port *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Port_inplace_sub(Port *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Port_inplace_div(Port *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Port_get_mul(Port *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Port_set_mul(Port *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Port_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Port_get_add(Port *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Port_set_add(Port *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Port_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Port_out(Port *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Port_apply_risetime(void *object, double value, const asig_stream *source)
{
    filter_error(asig_port_set_risetime(object, value, source));
}

static PyObject *Port_setRiseTime(Port *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->risetime, Port_apply_risetime, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Port_get_risetime(Port *self, void *closure)
{
    return Asig_GetParameter(&self->risetime, self->dsp.risetime);
}

static int Port_set_risetime(Port *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete risetime.");

        return -1;
    }

    PyObject *result = Port_setRiseTime(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Port_apply_falltime(void *object, double value, const asig_stream *source)
{
    filter_error(asig_port_set_falltime(object, value, source));
}

static PyObject *Port_setFallTime(Port *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->falltime, Port_apply_falltime, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Port_get_falltime(Port *self, void *closure)
{
    return Asig_GetParameter(&self->falltime, self->dsp.falltime);
}

static int Port_set_falltime(Port *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete falltime.");

        return -1;
    }

    PyObject *result = Port_setFallTime(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Port_get_input(Port *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int Port_set_input(Port *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_port_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *Port_setInput(Port *self, PyObject *arg)
{
    if (Port_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Port_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *risetime = NULL;
    PyObject *falltime = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    asig_sample initial = 0;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "risetime", "falltime", "init", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        TYPE_O_OOFOO,
        keywords,
        &input,
        &risetime,
        &falltime,
        &initial,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Port *self = (Port *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_port_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        initial,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Port_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (risetime)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setRiseTime", risetime);
    }

    if (falltime)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFallTime", falltime);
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

/* Native-backed properties and immutable binding identities for Port. */
static PyGetSetDef Port_getset[] = {
    {"input", (getter)Port_get_input, (setter)Port_set_input, NULL, NULL},
    {"risetime", (getter)Port_get_risetime, (setter)Port_set_risetime, NULL, NULL},
    {"falltime", (getter)Port_get_falltime, (setter)Port_set_falltime, NULL, NULL},
    {"mul", (getter)Port_get_mul, (setter)Port_set_mul, NULL, NULL},
    {"add", (getter)Port_get_add, (setter)Port_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Port. */
static PyMemberDef Port_members[] = {
    {"server", T_OBJECT_EX, offsetof(Port, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Port, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Port. */
static PyMethodDef Port_methods[] = {
    {"getServer", (PyCFunction)Port_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Port_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Port_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Port_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Port_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Port_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Port_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)Port_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)Port_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)Port_setInput, METH_O, "setInput."},
    {"setRiseTime", (PyCFunction)Port_setRiseTime, METH_O, "setRiseTime."},
    {"setFallTime", (PyCFunction)Port_setFallTime, METH_O, "setFallTime."},
    {NULL}
};

/* Python heap type slots for Port. */
static PyType_Slot PortType_slots[] = {
    {Py_tp_doc, "Port objects. Generates a portamento filter."},
    {Py_tp_dealloc, Port_dealloc},
    {Py_tp_traverse, Port_traverse},
    {Py_tp_clear, Port_clear},
    {Py_tp_methods, Port_methods},
    {Py_tp_members, Port_members},
    {Py_tp_getset, Port_getset},
    {Py_tp_new, Port_new},
    {Py_nb_multiply, Port_multiply},
    {Py_nb_add, Port_add},
    {Py_nb_subtract, Port_sub},
    {Py_nb_true_divide, Port_div},
    {Py_nb_inplace_multiply, Port_inplace_multiply},
    {Py_nb_inplace_add, Port_inplace_add},
    {Py_nb_inplace_subtract, Port_inplace_sub},
    {Py_nb_inplace_true_divide, Port_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Port. */
static PyType_Spec PortType_spec = {
    "_pyo.Port_base", sizeof(Port), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, PortType_slots
};

PyTypeObject *PyoCreatePortType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &PortType_spec, NULL);
}

/* Python source owners and concrete native Tone state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter freq;
    asig_tone dsp;
} Tone;

static void Tone_compute(Tone *self)
{
    asig_tone_process(&self->dsp);
}

static int Tone_traverse(Tone *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);

    return 0;
}

static int Tone_clear(Tone *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_tone_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->freq);
    Py_CLEAR(self->server);

    return 0;
}

static void Tone_dealloc(Tone *self)
{
    pyo_GC_UNTRACK(self);
    Tone_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Tone_getServer(Tone *self)
{
    GET_SERVER
}

static PyObject *Tone_getStream(Tone *self)
{
    GET_STREAM
}

static PyObject *Tone_play(Tone *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Tone_stop(Tone *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Tone_setMul(Tone *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Tone_setAdd(Tone *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Tone_setDiv(Tone *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Tone_setSub(Tone *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Tone_multiply(Tone *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Tone_add(Tone *self, PyObject *arg)
{
    ADD
}

static PyObject *Tone_sub(Tone *self, PyObject *arg)
{
    SUB
}

static PyObject *Tone_div(Tone *self, PyObject *arg)
{
    DIV
}

static PyObject *Tone_inplace_multiply(Tone *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Tone_inplace_add(Tone *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Tone_inplace_sub(Tone *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Tone_inplace_div(Tone *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Tone_get_mul(Tone *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Tone_set_mul(Tone *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Tone_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Tone_get_add(Tone *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Tone_set_add(Tone *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Tone_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Tone_out(Tone *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Tone_apply_freq(void *object, double value, const asig_stream *source)
{
    filter_error(asig_tone_set_freq(object, value, source));
}

static PyObject *Tone_setFreq(Tone *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, Tone_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Tone_get_freq(Tone *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int Tone_set_freq(Tone *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = Tone_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Tone_get_input(Tone *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int Tone_set_input(Tone *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_tone_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *Tone_setInput(Tone *self, PyObject *arg)
{
    if (Tone_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Tone_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *freq = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOO",
        keywords,
        &input,
        &freq,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Tone *self = (Tone *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_tone_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Tone_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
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

/* Native-backed properties and immutable binding identities for Tone. */
static PyGetSetDef Tone_getset[] = {
    {"input", (getter)Tone_get_input, (setter)Tone_set_input, NULL, NULL},
    {"freq", (getter)Tone_get_freq, (setter)Tone_set_freq, NULL, NULL},
    {"mul", (getter)Tone_get_mul, (setter)Tone_set_mul, NULL, NULL},
    {"add", (getter)Tone_get_add, (setter)Tone_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Tone. */
static PyMemberDef Tone_members[] = {
    {"server", T_OBJECT_EX, offsetof(Tone, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Tone, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Tone. */
static PyMethodDef Tone_methods[] = {
    {"getServer", (PyCFunction)Tone_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Tone_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Tone_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Tone_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Tone_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Tone_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Tone_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)Tone_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)Tone_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)Tone_setInput, METH_O, "setInput."},
    {"setFreq", (PyCFunction)Tone_setFreq, METH_O, "setFreq."},
    {NULL}
};

/* Python heap type slots for Tone. */
static PyType_Slot ToneType_slots[] = {
    {Py_tp_doc, "Tone objects. One-pole recursive lowpass filter."},
    {Py_tp_dealloc, Tone_dealloc},
    {Py_tp_traverse, Tone_traverse},
    {Py_tp_clear, Tone_clear},
    {Py_tp_methods, Tone_methods},
    {Py_tp_members, Tone_members},
    {Py_tp_getset, Tone_getset},
    {Py_tp_new, Tone_new},
    {Py_nb_multiply, Tone_multiply},
    {Py_nb_add, Tone_add},
    {Py_nb_subtract, Tone_sub},
    {Py_nb_true_divide, Tone_div},
    {Py_nb_inplace_multiply, Tone_inplace_multiply},
    {Py_nb_inplace_add, Tone_inplace_add},
    {Py_nb_inplace_subtract, Tone_inplace_sub},
    {Py_nb_inplace_true_divide, Tone_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Tone. */
static PyType_Spec ToneType_spec = {
    "_pyo.Tone_base", sizeof(Tone), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, ToneType_slots
};

PyTypeObject *PyoCreateToneType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ToneType_spec, NULL);
}

/* Python source owners and concrete native Atone state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter freq;
    asig_atone dsp;
} Atone;

static void Atone_compute(Atone *self)
{
    asig_atone_process(&self->dsp);
}

static int Atone_traverse(Atone *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);

    return 0;
}

static int Atone_clear(Atone *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_atone_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->freq);
    Py_CLEAR(self->server);

    return 0;
}

static void Atone_dealloc(Atone *self)
{
    pyo_GC_UNTRACK(self);
    Atone_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Atone_getServer(Atone *self)
{
    GET_SERVER
}

static PyObject *Atone_getStream(Atone *self)
{
    GET_STREAM
}

static PyObject *Atone_play(Atone *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Atone_stop(Atone *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Atone_setMul(Atone *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Atone_setAdd(Atone *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Atone_setDiv(Atone *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Atone_setSub(Atone *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Atone_multiply(Atone *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Atone_add(Atone *self, PyObject *arg)
{
    ADD
}

static PyObject *Atone_sub(Atone *self, PyObject *arg)
{
    SUB
}

static PyObject *Atone_div(Atone *self, PyObject *arg)
{
    DIV
}

static PyObject *Atone_inplace_multiply(Atone *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Atone_inplace_add(Atone *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Atone_inplace_sub(Atone *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Atone_inplace_div(Atone *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Atone_get_mul(Atone *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Atone_set_mul(Atone *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Atone_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Atone_get_add(Atone *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Atone_set_add(Atone *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Atone_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Atone_out(Atone *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Atone_apply_freq(void *object, double value, const asig_stream *source)
{
    filter_error(asig_atone_set_freq(object, value, source));
}

static PyObject *Atone_setFreq(Atone *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, Atone_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Atone_get_freq(Atone *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int Atone_set_freq(Atone *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = Atone_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Atone_get_input(Atone *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int Atone_set_input(Atone *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_atone_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *Atone_setInput(Atone *self, PyObject *arg)
{
    if (Atone_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Atone_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *freq = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOO",
        keywords,
        &input,
        &freq,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Atone *self = (Atone *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_atone_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Atone_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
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

/* Native-backed properties and immutable binding identities for Atone. */
static PyGetSetDef Atone_getset[] = {
    {"input", (getter)Atone_get_input, (setter)Atone_set_input, NULL, NULL},
    {"freq", (getter)Atone_get_freq, (setter)Atone_set_freq, NULL, NULL},
    {"mul", (getter)Atone_get_mul, (setter)Atone_set_mul, NULL, NULL},
    {"add", (getter)Atone_get_add, (setter)Atone_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Atone. */
static PyMemberDef Atone_members[] = {
    {"server", T_OBJECT_EX, offsetof(Atone, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Atone, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Atone. */
static PyMethodDef Atone_methods[] = {
    {"getServer", (PyCFunction)Atone_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Atone_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Atone_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Atone_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Atone_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Atone_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Atone_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)Atone_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)Atone_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)Atone_setInput, METH_O, "setInput."},
    {"setFreq", (PyCFunction)Atone_setFreq, METH_O, "setFreq."},
    {NULL}
};

/* Python heap type slots for Atone. */
static PyType_Slot AtoneType_slots[] = {
    {Py_tp_doc, "Atone objects. One-pole recursive lowpass filter."},
    {Py_tp_dealloc, Atone_dealloc},
    {Py_tp_traverse, Atone_traverse},
    {Py_tp_clear, Atone_clear},
    {Py_tp_methods, Atone_methods},
    {Py_tp_members, Atone_members},
    {Py_tp_getset, Atone_getset},
    {Py_tp_new, Atone_new},
    {Py_nb_multiply, Atone_multiply},
    {Py_nb_add, Atone_add},
    {Py_nb_subtract, Atone_sub},
    {Py_nb_true_divide, Atone_div},
    {Py_nb_inplace_multiply, Atone_inplace_multiply},
    {Py_nb_inplace_add, Atone_inplace_add},
    {Py_nb_inplace_subtract, Atone_inplace_sub},
    {Py_nb_inplace_true_divide, Atone_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Atone. */
static PyType_Spec AtoneType_spec = {
    "_pyo.Atone_base", sizeof(Atone), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, AtoneType_slots
};

PyTypeObject *PyoCreateAtoneType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &AtoneType_spec, NULL);
}

/* Python source owners and concrete native DCBlock state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    asig_dc_block dsp;
} DCBlock;

static void DCBlock_compute(DCBlock *self)
{
    asig_dc_block_process(&self->dsp);
}

static int DCBlock_traverse(DCBlock *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);

    return 0;
}

static int DCBlock_clear(DCBlock *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_dc_block_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Py_CLEAR(self->server);

    return 0;
}

static void DCBlock_dealloc(DCBlock *self)
{
    pyo_GC_UNTRACK(self);
    DCBlock_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *DCBlock_getServer(DCBlock *self)
{
    GET_SERVER
}

static PyObject *DCBlock_getStream(DCBlock *self)
{
    GET_STREAM
}

static PyObject *DCBlock_play(DCBlock *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *DCBlock_stop(DCBlock *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *DCBlock_setMul(DCBlock *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *DCBlock_setAdd(DCBlock *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *DCBlock_setDiv(DCBlock *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *DCBlock_setSub(DCBlock *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *DCBlock_multiply(DCBlock *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *DCBlock_add(DCBlock *self, PyObject *arg)
{
    ADD
}

static PyObject *DCBlock_sub(DCBlock *self, PyObject *arg)
{
    SUB
}

static PyObject *DCBlock_div(DCBlock *self, PyObject *arg)
{
    DIV
}

static PyObject *DCBlock_inplace_multiply(DCBlock *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *DCBlock_inplace_add(DCBlock *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *DCBlock_inplace_sub(DCBlock *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *DCBlock_inplace_div(DCBlock *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *DCBlock_get_mul(DCBlock *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int DCBlock_set_mul(DCBlock *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = DCBlock_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *DCBlock_get_add(DCBlock *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int DCBlock_set_add(DCBlock *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = DCBlock_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *DCBlock_out(DCBlock *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *DCBlock_get_input(DCBlock *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int DCBlock_set_input(DCBlock *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_dc_block_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *DCBlock_setInput(DCBlock *self, PyObject *arg)
{
    if (DCBlock_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *DCBlock_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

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
        return NULL;
    }

    DCBlock *self = (DCBlock *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_dc_block_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(DCBlock_compute));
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

/* Native-backed properties and immutable binding identities for DCBlock. */
static PyGetSetDef DCBlock_getset[] = {
    {"input", (getter)DCBlock_get_input, (setter)DCBlock_set_input, NULL, NULL},
    {"mul", (getter)DCBlock_get_mul, (setter)DCBlock_set_mul, NULL, NULL},
    {"add", (getter)DCBlock_get_add, (setter)DCBlock_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for DCBlock. */
static PyMemberDef DCBlock_members[] = {
    {"server", T_OBJECT_EX, offsetof(DCBlock, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(DCBlock, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for DCBlock. */
static PyMethodDef DCBlock_methods[] = {
    {"getServer", (PyCFunction)DCBlock_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)DCBlock_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)DCBlock_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)DCBlock_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)DCBlock_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)DCBlock_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)DCBlock_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)DCBlock_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)DCBlock_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)DCBlock_setInput, METH_O, "setInput."},
    {NULL}
};

/* Python heap type slots for DCBlock. */
static PyType_Slot DCBlockType_slots[] = {
    {Py_tp_doc, "DCBlock objects. Implements the DC blocking filter."},
    {Py_tp_dealloc, DCBlock_dealloc},
    {Py_tp_traverse, DCBlock_traverse},
    {Py_tp_clear, DCBlock_clear},
    {Py_tp_methods, DCBlock_methods},
    {Py_tp_members, DCBlock_members},
    {Py_tp_getset, DCBlock_getset},
    {Py_tp_new, DCBlock_new},
    {Py_nb_multiply, DCBlock_multiply},
    {Py_nb_add, DCBlock_add},
    {Py_nb_subtract, DCBlock_sub},
    {Py_nb_true_divide, DCBlock_div},
    {Py_nb_inplace_multiply, DCBlock_inplace_multiply},
    {Py_nb_inplace_add, DCBlock_inplace_add},
    {Py_nb_inplace_subtract, DCBlock_inplace_sub},
    {Py_nb_inplace_true_divide, DCBlock_inplace_div},
    {0, NULL}
};

/* Python heap type specification for DCBlock. */
static PyType_Spec DCBlockType_spec = {
    "_pyo.DCBlock_base", sizeof(DCBlock), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, DCBlockType_slots
};

PyTypeObject *PyoCreateDCBlockType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &DCBlockType_spec, NULL);
}

/* Python source owners and concrete native Allpass state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter delay;
    AsigParameter feedback;
    asig_allpass dsp;
} Allpass;

static void Allpass_compute(Allpass *self)
{
    asig_allpass_process(&self->dsp);
}

static int Allpass_traverse(Allpass *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->delay.object);
    Py_VISIT(self->delay.stream);
    Py_VISIT(self->feedback.object);
    Py_VISIT(self->feedback.stream);

    return 0;
}

static int Allpass_clear(Allpass *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_allpass_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->delay);
    Asig_ClearParameter(&self->feedback);
    Py_CLEAR(self->server);

    return 0;
}

static void Allpass_dealloc(Allpass *self)
{
    pyo_GC_UNTRACK(self);
    Allpass_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Allpass_getServer(Allpass *self)
{
    GET_SERVER
}

static PyObject *Allpass_getStream(Allpass *self)
{
    GET_STREAM
}

static PyObject *Allpass_play(Allpass *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Allpass_stop(Allpass *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Allpass_setMul(Allpass *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Allpass_setAdd(Allpass *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Allpass_setDiv(Allpass *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Allpass_setSub(Allpass *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Allpass_multiply(Allpass *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Allpass_add(Allpass *self, PyObject *arg)
{
    ADD
}

static PyObject *Allpass_sub(Allpass *self, PyObject *arg)
{
    SUB
}

static PyObject *Allpass_div(Allpass *self, PyObject *arg)
{
    DIV
}

static PyObject *Allpass_inplace_multiply(Allpass *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Allpass_inplace_add(Allpass *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Allpass_inplace_sub(Allpass *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Allpass_inplace_div(Allpass *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Allpass_get_mul(Allpass *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Allpass_set_mul(Allpass *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Allpass_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Allpass_get_add(Allpass *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Allpass_set_add(Allpass *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Allpass_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Allpass_out(Allpass *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Allpass_apply_delay(void *object, double value, const asig_stream *source)
{
    filter_error(asig_allpass_set_delay(object, value, source));
}

static PyObject *Allpass_setDelay(Allpass *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->delay, Allpass_apply_delay, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Allpass_get_delay(Allpass *self, void *closure)
{
    return Asig_GetParameter(&self->delay, self->dsp.delay);
}

static int Allpass_set_delay(Allpass *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete delay.");

        return -1;
    }

    PyObject *result = Allpass_setDelay(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Allpass_apply_feedback(void *object, double value, const asig_stream *source)
{
    filter_error(asig_allpass_set_feedback(object, value, source));
}

static PyObject *Allpass_setFeedback(Allpass *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->feedback, Allpass_apply_feedback, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Allpass_get_feedback(Allpass *self, void *closure)
{
    return Asig_GetParameter(&self->feedback, self->dsp.feedback);
}

static int Allpass_set_feedback(Allpass *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete feedback.");

        return -1;
    }

    PyObject *result = Allpass_setFeedback(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Allpass_get_input(Allpass *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int Allpass_set_input(Allpass *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_allpass_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *Allpass_setInput(Allpass *self, PyObject *arg)
{
    if (Allpass_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Allpass_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *delay = NULL;
    PyObject *feedback = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    asig_sample max_delay = 1;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "delay", "feedback", "maxDelay", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        TYPE_O_OOFOO,
        keywords,
        &input,
        &delay,
        &feedback,
        &max_delay,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Allpass *self = (Allpass *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_allpass_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        max_delay,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Allpass_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (delay)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDelay", delay);
    }

    if (feedback)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFeedback", feedback);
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

/* Native-backed properties and immutable binding identities for Allpass. */
static PyGetSetDef Allpass_getset[] = {
    {"input", (getter)Allpass_get_input, (setter)Allpass_set_input, NULL, NULL},
    {"delay", (getter)Allpass_get_delay, (setter)Allpass_set_delay, NULL, NULL},
    {"feedback", (getter)Allpass_get_feedback, (setter)Allpass_set_feedback, NULL, NULL},
    {"mul", (getter)Allpass_get_mul, (setter)Allpass_set_mul, NULL, NULL},
    {"add", (getter)Allpass_get_add, (setter)Allpass_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Allpass. */
static PyMemberDef Allpass_members[] = {
    {"server", T_OBJECT_EX, offsetof(Allpass, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Allpass, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Allpass. */
static PyMethodDef Allpass_methods[] = {
    {"getServer", (PyCFunction)Allpass_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Allpass_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Allpass_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Allpass_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Allpass_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Allpass_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Allpass_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)Allpass_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)Allpass_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)Allpass_setInput, METH_O, "setInput."},
    {"setDelay", (PyCFunction)Allpass_setDelay, METH_O, "setDelay."},
    {"setFeedback", (PyCFunction)Allpass_setFeedback, METH_O, "setFeedback."},
    {NULL}
};

/* Python heap type slots for Allpass. */
static PyType_Slot AllpassType_slots[] = {
    {Py_tp_doc, "Allpass objects. Allpass signal by x samples."},
    {Py_tp_dealloc, Allpass_dealloc},
    {Py_tp_traverse, Allpass_traverse},
    {Py_tp_clear, Allpass_clear},
    {Py_tp_methods, Allpass_methods},
    {Py_tp_members, Allpass_members},
    {Py_tp_getset, Allpass_getset},
    {Py_tp_new, Allpass_new},
    {Py_nb_multiply, Allpass_multiply},
    {Py_nb_add, Allpass_add},
    {Py_nb_subtract, Allpass_sub},
    {Py_nb_true_divide, Allpass_div},
    {Py_nb_inplace_multiply, Allpass_inplace_multiply},
    {Py_nb_inplace_add, Allpass_inplace_add},
    {Py_nb_inplace_subtract, Allpass_inplace_sub},
    {Py_nb_inplace_true_divide, Allpass_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Allpass. */
static PyType_Spec AllpassType_spec = {
    "_pyo.Allpass_base", sizeof(Allpass), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, AllpassType_slots
};

PyTypeObject *PyoCreateAllpassType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &AllpassType_spec, NULL);
}

/* Python source owners and concrete native Allpass2 state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter freq;
    AsigParameter bw;
    asig_allpass2 dsp;
} Allpass2;

static void Allpass2_compute(Allpass2 *self)
{
    asig_allpass2_process(&self->dsp);
}

static int Allpass2_traverse(Allpass2 *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->bw.object);
    Py_VISIT(self->bw.stream);

    return 0;
}

static int Allpass2_clear(Allpass2 *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_allpass2_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->bw);
    Py_CLEAR(self->server);

    return 0;
}

static void Allpass2_dealloc(Allpass2 *self)
{
    pyo_GC_UNTRACK(self);
    Allpass2_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Allpass2_getServer(Allpass2 *self)
{
    GET_SERVER
}

static PyObject *Allpass2_getStream(Allpass2 *self)
{
    GET_STREAM
}

static PyObject *Allpass2_play(Allpass2 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Allpass2_stop(Allpass2 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Allpass2_setMul(Allpass2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Allpass2_setAdd(Allpass2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Allpass2_setDiv(Allpass2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Allpass2_setSub(Allpass2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Allpass2_multiply(Allpass2 *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Allpass2_add(Allpass2 *self, PyObject *arg)
{
    ADD
}

static PyObject *Allpass2_sub(Allpass2 *self, PyObject *arg)
{
    SUB
}

static PyObject *Allpass2_div(Allpass2 *self, PyObject *arg)
{
    DIV
}

static PyObject *Allpass2_inplace_multiply(Allpass2 *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Allpass2_inplace_add(Allpass2 *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Allpass2_inplace_sub(Allpass2 *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Allpass2_inplace_div(Allpass2 *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Allpass2_get_mul(Allpass2 *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Allpass2_set_mul(Allpass2 *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Allpass2_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Allpass2_get_add(Allpass2 *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Allpass2_set_add(Allpass2 *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Allpass2_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Allpass2_out(Allpass2 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Allpass2_apply_freq(void *object, double value, const asig_stream *source)
{
    filter_error(asig_allpass2_set_freq(object, value, source));
}

static PyObject *Allpass2_setFreq(Allpass2 *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, Allpass2_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Allpass2_get_freq(Allpass2 *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int Allpass2_set_freq(Allpass2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = Allpass2_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Allpass2_apply_bw(void *object, double value, const asig_stream *source)
{
    filter_error(asig_allpass2_set_bw(object, value, source));
}

static PyObject *Allpass2_setBw(Allpass2 *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->bw, Allpass2_apply_bw, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Allpass2_get_bw(Allpass2 *self, void *closure)
{
    return Asig_GetParameter(&self->bw, self->dsp.bw);
}

static int Allpass2_set_bw(Allpass2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete bw.");

        return -1;
    }

    PyObject *result = Allpass2_setBw(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Allpass2_get_input(Allpass2 *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int Allpass2_set_input(Allpass2 *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_allpass2_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *Allpass2_setInput(Allpass2 *self, PyObject *arg)
{
    if (Allpass2_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Allpass2_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *freq = NULL;
    PyObject *bw = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq", "bw", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOO",
        keywords,
        &input,
        &freq,
        &bw,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Allpass2 *self = (Allpass2 *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_allpass2_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Allpass2_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (bw)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setBw", bw);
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

/* Native-backed properties and immutable binding identities for Allpass2. */
static PyGetSetDef Allpass2_getset[] = {
    {"input", (getter)Allpass2_get_input, (setter)Allpass2_set_input, NULL, NULL},
    {"freq", (getter)Allpass2_get_freq, (setter)Allpass2_set_freq, NULL, NULL},
    {"bw", (getter)Allpass2_get_bw, (setter)Allpass2_set_bw, NULL, NULL},
    {"mul", (getter)Allpass2_get_mul, (setter)Allpass2_set_mul, NULL, NULL},
    {"add", (getter)Allpass2_get_add, (setter)Allpass2_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Allpass2. */
static PyMemberDef Allpass2_members[] = {
    {"server", T_OBJECT_EX, offsetof(Allpass2, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Allpass2, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Allpass2. */
static PyMethodDef Allpass2_methods[] = {
    {"getServer", (PyCFunction)Allpass2_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Allpass2_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Allpass2_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Allpass2_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Allpass2_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Allpass2_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Allpass2_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)Allpass2_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)Allpass2_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)Allpass2_setInput, METH_O, "setInput."},
    {"setFreq", (PyCFunction)Allpass2_setFreq, METH_O, "setFreq."},
    {"setBw", (PyCFunction)Allpass2_setBw, METH_O, "setBw."},
    {NULL}
};

/* Python heap type slots for Allpass2. */
static PyType_Slot Allpass2Type_slots[] = {
    {Py_tp_doc, "Allpass2 objects. Second order allpass filter."},
    {Py_tp_dealloc, Allpass2_dealloc},
    {Py_tp_traverse, Allpass2_traverse},
    {Py_tp_clear, Allpass2_clear},
    {Py_tp_methods, Allpass2_methods},
    {Py_tp_members, Allpass2_members},
    {Py_tp_getset, Allpass2_getset},
    {Py_tp_new, Allpass2_new},
    {Py_nb_multiply, Allpass2_multiply},
    {Py_nb_add, Allpass2_add},
    {Py_nb_subtract, Allpass2_sub},
    {Py_nb_true_divide, Allpass2_div},
    {Py_nb_inplace_multiply, Allpass2_inplace_multiply},
    {Py_nb_inplace_add, Allpass2_inplace_add},
    {Py_nb_inplace_subtract, Allpass2_inplace_sub},
    {Py_nb_inplace_true_divide, Allpass2_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Allpass2. */
static PyType_Spec Allpass2Type_spec = {
    "_pyo.Allpass2_base", sizeof(Allpass2), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, Allpass2Type_slots
};

PyTypeObject *PyoCreateAllpass2Type(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &Allpass2Type_spec, NULL);
}

/* Python source owners and concrete native Phaser state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter freq;
    AsigParameter spread;
    AsigParameter q;
    AsigParameter feedback;
    asig_phaser dsp;
} Phaser;

static void Phaser_compute(Phaser *self)
{
    asig_phaser_process(&self->dsp);
}

static int Phaser_traverse(Phaser *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->spread.object);
    Py_VISIT(self->spread.stream);
    Py_VISIT(self->q.object);
    Py_VISIT(self->q.stream);
    Py_VISIT(self->feedback.object);
    Py_VISIT(self->feedback.stream);

    return 0;
}

static int Phaser_clear(Phaser *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_phaser_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->spread);
    Asig_ClearParameter(&self->q);
    Asig_ClearParameter(&self->feedback);
    Py_CLEAR(self->server);

    return 0;
}

static void Phaser_dealloc(Phaser *self)
{
    pyo_GC_UNTRACK(self);
    Phaser_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Phaser_getServer(Phaser *self)
{
    GET_SERVER
}

static PyObject *Phaser_getStream(Phaser *self)
{
    GET_STREAM
}

static PyObject *Phaser_play(Phaser *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Phaser_stop(Phaser *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Phaser_setMul(Phaser *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Phaser_setAdd(Phaser *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Phaser_setDiv(Phaser *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Phaser_setSub(Phaser *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Phaser_multiply(Phaser *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Phaser_add(Phaser *self, PyObject *arg)
{
    ADD
}

static PyObject *Phaser_sub(Phaser *self, PyObject *arg)
{
    SUB
}

static PyObject *Phaser_div(Phaser *self, PyObject *arg)
{
    DIV
}

static PyObject *Phaser_inplace_multiply(Phaser *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Phaser_inplace_add(Phaser *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Phaser_inplace_sub(Phaser *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Phaser_inplace_div(Phaser *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Phaser_get_mul(Phaser *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Phaser_set_mul(Phaser *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Phaser_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Phaser_get_add(Phaser *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Phaser_set_add(Phaser *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Phaser_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Phaser_out(Phaser *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Phaser_apply_freq(void *object, double value, const asig_stream *source)
{
    filter_error(asig_phaser_set_freq(object, value, source));
}

static PyObject *Phaser_setFreq(Phaser *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, Phaser_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Phaser_get_freq(Phaser *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int Phaser_set_freq(Phaser *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = Phaser_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Phaser_apply_spread(void *object, double value, const asig_stream *source)
{
    filter_error(asig_phaser_set_spread(object, value, source));
}

static PyObject *Phaser_setSpread(Phaser *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->spread, Phaser_apply_spread, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Phaser_get_spread(Phaser *self, void *closure)
{
    return Asig_GetParameter(&self->spread, self->dsp.spread);
}

static int Phaser_set_spread(Phaser *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete spread.");

        return -1;
    }

    PyObject *result = Phaser_setSpread(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Phaser_apply_q(void *object, double value, const asig_stream *source)
{
    filter_error(asig_phaser_set_q(object, value, source));
}

static PyObject *Phaser_setQ(Phaser *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->q, Phaser_apply_q, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Phaser_get_q(Phaser *self, void *closure)
{
    return Asig_GetParameter(&self->q, self->dsp.q);
}

static int Phaser_set_q(Phaser *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete q.");

        return -1;
    }

    PyObject *result = Phaser_setQ(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Phaser_apply_feedback(void *object, double value, const asig_stream *source)
{
    filter_error(asig_phaser_set_feedback(object, value, source));
}

static PyObject *Phaser_setFeedback(Phaser *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->feedback, Phaser_apply_feedback, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Phaser_get_feedback(Phaser *self, void *closure)
{
    return Asig_GetParameter(&self->feedback, self->dsp.feedback);
}

static int Phaser_set_feedback(Phaser *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete feedback.");

        return -1;
    }

    PyObject *result = Phaser_setFeedback(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Phaser_get_input(Phaser *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int Phaser_set_input(Phaser *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_phaser_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *Phaser_setInput(Phaser *self, PyObject *arg)
{
    if (Phaser_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Phaser_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *freq = NULL;
    PyObject *spread = NULL;
    PyObject *q = NULL;
    PyObject *feedback = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    int stages = 8;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq", "spread", "q", "feedback", "num", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOOiOO",
        keywords,
        &input,
        &freq,
        &spread,
        &q,
        &feedback,
        &stages,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Phaser *self = (Phaser *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_phaser_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        stages,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Phaser_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (spread)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setSpread", spread);
    }

    if (q)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setQ", q);
    }

    if (feedback)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFeedback", feedback);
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

/* Native-backed properties and immutable binding identities for Phaser. */
static PyGetSetDef Phaser_getset[] = {
    {"input", (getter)Phaser_get_input, (setter)Phaser_set_input, NULL, NULL},
    {"freq", (getter)Phaser_get_freq, (setter)Phaser_set_freq, NULL, NULL},
    {"spread", (getter)Phaser_get_spread, (setter)Phaser_set_spread, NULL, NULL},
    {"q", (getter)Phaser_get_q, (setter)Phaser_set_q, NULL, NULL},
    {"feedback", (getter)Phaser_get_feedback, (setter)Phaser_set_feedback, NULL, NULL},
    {"mul", (getter)Phaser_get_mul, (setter)Phaser_set_mul, NULL, NULL},
    {"add", (getter)Phaser_get_add, (setter)Phaser_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Phaser. */
static PyMemberDef Phaser_members[] = {
    {"server", T_OBJECT_EX, offsetof(Phaser, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Phaser, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Phaser. */
static PyMethodDef Phaser_methods[] = {
    {"getServer", (PyCFunction)Phaser_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Phaser_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Phaser_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Phaser_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Phaser_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Phaser_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Phaser_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)Phaser_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)Phaser_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)Phaser_setInput, METH_O, "setInput."},
    {"setFreq", (PyCFunction)Phaser_setFreq, METH_O, "setFreq."},
    {"setSpread", (PyCFunction)Phaser_setSpread, METH_O, "setSpread."},
    {"setQ", (PyCFunction)Phaser_setQ, METH_O, "setQ."},
    {"setFeedback", (PyCFunction)Phaser_setFeedback, METH_O, "setFeedback."},
    {NULL}
};

/* Python heap type slots for Phaser. */
static PyType_Slot PhaserType_slots[] = {
    {Py_tp_doc, "Phaser objects. Multi-stages second order allpass filters."},
    {Py_tp_dealloc, Phaser_dealloc},
    {Py_tp_traverse, Phaser_traverse},
    {Py_tp_clear, Phaser_clear},
    {Py_tp_methods, Phaser_methods},
    {Py_tp_members, Phaser_members},
    {Py_tp_getset, Phaser_getset},
    {Py_tp_new, Phaser_new},
    {Py_nb_multiply, Phaser_multiply},
    {Py_nb_add, Phaser_add},
    {Py_nb_subtract, Phaser_sub},
    {Py_nb_true_divide, Phaser_div},
    {Py_nb_inplace_multiply, Phaser_inplace_multiply},
    {Py_nb_inplace_add, Phaser_inplace_add},
    {Py_nb_inplace_subtract, Phaser_inplace_sub},
    {Py_nb_inplace_true_divide, Phaser_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Phaser. */
static PyType_Spec PhaserType_spec = {
    "_pyo.Phaser_base", sizeof(Phaser), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, PhaserType_slots
};

PyTypeObject *PyoCreatePhaserType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &PhaserType_spec, NULL);
}

/* Python source owners and concrete native Vocoder state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter input2;
    AsigParameter freq;
    AsigParameter spread;
    AsigParameter q;
    AsigParameter slope;
    asig_vocoder dsp;
} Vocoder;

static void Vocoder_compute(Vocoder *self)
{
    asig_vocoder_process(&self->dsp);
}

static int Vocoder_traverse(Vocoder *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->input2.object);
    Py_VISIT(self->input2.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->spread.object);
    Py_VISIT(self->spread.stream);
    Py_VISIT(self->q.object);
    Py_VISIT(self->q.stream);
    Py_VISIT(self->slope.object);
    Py_VISIT(self->slope.stream);

    return 0;
}

static int Vocoder_clear(Vocoder *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_vocoder_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->input2);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->spread);
    Asig_ClearParameter(&self->q);
    Asig_ClearParameter(&self->slope);
    Py_CLEAR(self->server);

    return 0;
}

static void Vocoder_dealloc(Vocoder *self)
{
    pyo_GC_UNTRACK(self);
    Vocoder_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Vocoder_getServer(Vocoder *self)
{
    GET_SERVER
}

static PyObject *Vocoder_getStream(Vocoder *self)
{
    GET_STREAM
}

static PyObject *Vocoder_play(Vocoder *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Vocoder_stop(Vocoder *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Vocoder_setMul(Vocoder *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Vocoder_setAdd(Vocoder *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Vocoder_setDiv(Vocoder *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Vocoder_setSub(Vocoder *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Vocoder_multiply(Vocoder *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Vocoder_add(Vocoder *self, PyObject *arg)
{
    ADD
}

static PyObject *Vocoder_sub(Vocoder *self, PyObject *arg)
{
    SUB
}

static PyObject *Vocoder_div(Vocoder *self, PyObject *arg)
{
    DIV
}

static PyObject *Vocoder_inplace_multiply(Vocoder *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Vocoder_inplace_add(Vocoder *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Vocoder_inplace_sub(Vocoder *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Vocoder_inplace_div(Vocoder *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Vocoder_get_mul(Vocoder *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Vocoder_set_mul(Vocoder *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Vocoder_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Vocoder_get_add(Vocoder *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Vocoder_set_add(Vocoder *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Vocoder_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Vocoder_out(Vocoder *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Vocoder_apply_freq(void *object, double value, const asig_stream *source)
{
    filter_error(asig_vocoder_set_freq(object, value, source));
}

static PyObject *Vocoder_setFreq(Vocoder *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, Vocoder_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Vocoder_get_freq(Vocoder *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int Vocoder_set_freq(Vocoder *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = Vocoder_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Vocoder_apply_spread(void *object, double value, const asig_stream *source)
{
    filter_error(asig_vocoder_set_spread(object, value, source));
}

static PyObject *Vocoder_setSpread(Vocoder *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->spread, Vocoder_apply_spread, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Vocoder_get_spread(Vocoder *self, void *closure)
{
    return Asig_GetParameter(&self->spread, self->dsp.spread);
}

static int Vocoder_set_spread(Vocoder *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete spread.");

        return -1;
    }

    PyObject *result = Vocoder_setSpread(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Vocoder_apply_q(void *object, double value, const asig_stream *source)
{
    filter_error(asig_vocoder_set_q(object, value, source));
}

static PyObject *Vocoder_setQ(Vocoder *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->q, Vocoder_apply_q, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Vocoder_get_q(Vocoder *self, void *closure)
{
    return Asig_GetParameter(&self->q, self->dsp.q);
}

static int Vocoder_set_q(Vocoder *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete q.");

        return -1;
    }

    PyObject *result = Vocoder_setQ(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Vocoder_apply_slope(void *object, double value, const asig_stream *source)
{
    filter_error(asig_vocoder_set_slope(object, value, source));
}

static PyObject *Vocoder_setSlope(Vocoder *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->slope, Vocoder_apply_slope, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Vocoder_get_slope(Vocoder *self, void *closure)
{
    return Asig_GetParameter(&self->slope, self->dsp.slope);
}

static int Vocoder_set_slope(Vocoder *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete slope.");

        return -1;
    }

    PyObject *result = Vocoder_setSlope(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Vocoder_get_input(Vocoder *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int Vocoder_set_input(Vocoder *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_vocoder_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *Vocoder_setInput(Vocoder *self, PyObject *arg)
{
    if (Vocoder_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Vocoder_get_input2(Vocoder *self, void *closure)
{
    return Py_NewRef(self->input2.object);
}

static int Vocoder_set_input2(Vocoder *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input2.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_vocoder_set_input2(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input2);
    self->input2 = replacement;

    return 0;
}

static PyObject *Vocoder_setInput2(Vocoder *self, PyObject *arg)
{
    if (Vocoder_set_input2(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Vocoder_setStages(Vocoder *self, PyObject *arg)
{
    int value;
    if (filter_int(arg, &value) < 0 || filter_error(asig_vocoder_set_stages(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Vocoder_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *input2 = NULL;
    PyObject *freq = NULL;
    PyObject *spread = NULL;
    PyObject *q = NULL;
    PyObject *slope = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    int stages = 24;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "input2", "freq", "spread", "q", "slope", "stages", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO|OOOOiOO",
        keywords,
        &input,
        &input2,
        &freq,
        &spread,
        &q,
        &slope,
        &stages,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Vocoder *self = (Vocoder *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0 ||
        filter_input(&self->input2, input2, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_vocoder_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        self->input2.stream->core,
        stages,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Vocoder_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (spread)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setSpread", spread);
    }

    if (q)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setQ", q);
    }

    if (slope)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setSlope", slope);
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

/* Native-backed properties and immutable binding identities for Vocoder. */
static PyGetSetDef Vocoder_getset[] = {
    {"input", (getter)Vocoder_get_input, (setter)Vocoder_set_input, NULL, NULL},
    {"input2", (getter)Vocoder_get_input2, (setter)Vocoder_set_input2, NULL, NULL},
    {"freq", (getter)Vocoder_get_freq, (setter)Vocoder_set_freq, NULL, NULL},
    {"spread", (getter)Vocoder_get_spread, (setter)Vocoder_set_spread, NULL, NULL},
    {"q", (getter)Vocoder_get_q, (setter)Vocoder_set_q, NULL, NULL},
    {"slope", (getter)Vocoder_get_slope, (setter)Vocoder_set_slope, NULL, NULL},
    {"mul", (getter)Vocoder_get_mul, (setter)Vocoder_set_mul, NULL, NULL},
    {"add", (getter)Vocoder_get_add, (setter)Vocoder_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Vocoder. */
static PyMemberDef Vocoder_members[] = {
    {"server", T_OBJECT_EX, offsetof(Vocoder, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Vocoder, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Vocoder. */
static PyMethodDef Vocoder_methods[] = {
    {"getServer", (PyCFunction)Vocoder_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Vocoder_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Vocoder_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Vocoder_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Vocoder_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Vocoder_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Vocoder_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)Vocoder_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)Vocoder_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)Vocoder_setInput, METH_O, "setInput."},
    {"setInput2", (PyCFunction)Vocoder_setInput2, METH_O, "setInput2."},
    {"setFreq", (PyCFunction)Vocoder_setFreq, METH_O, "setFreq."},
    {"setSpread", (PyCFunction)Vocoder_setSpread, METH_O, "setSpread."},
    {"setQ", (PyCFunction)Vocoder_setQ, METH_O, "setQ."},
    {"setSlope", (PyCFunction)Vocoder_setSlope, METH_O, "setSlope."},
    {"setStages", (PyCFunction)Vocoder_setStages, METH_O, "setStages."},
    {NULL}
};

/* Python heap type slots for Vocoder. */
static PyType_Slot VocoderType_slots[] = {
    {Py_tp_doc, "Vocoder objects. Bank of bandpass filters implementing the vocoder effect."},
    {Py_tp_dealloc, Vocoder_dealloc},
    {Py_tp_traverse, Vocoder_traverse},
    {Py_tp_clear, Vocoder_clear},
    {Py_tp_methods, Vocoder_methods},
    {Py_tp_members, Vocoder_members},
    {Py_tp_getset, Vocoder_getset},
    {Py_tp_new, Vocoder_new},
    {Py_nb_multiply, Vocoder_multiply},
    {Py_nb_add, Vocoder_add},
    {Py_nb_subtract, Vocoder_sub},
    {Py_nb_true_divide, Vocoder_div},
    {Py_nb_inplace_multiply, Vocoder_inplace_multiply},
    {Py_nb_inplace_add, Vocoder_inplace_add},
    {Py_nb_inplace_subtract, Vocoder_inplace_sub},
    {Py_nb_inplace_true_divide, Vocoder_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Vocoder. */
static PyType_Spec VocoderType_spec = {
    "_pyo.Vocoder_base", sizeof(Vocoder), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, VocoderType_slots
};

PyTypeObject *PyoCreateVocoderType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &VocoderType_spec, NULL);
}

/* Python source owners and concrete native SVF state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter freq;
    AsigParameter q;
    AsigParameter type;
    asig_svf dsp;
} SVF;

static void SVF_compute(SVF *self)
{
    asig_svf_process(&self->dsp);
}

static int SVF_traverse(SVF *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->q.object);
    Py_VISIT(self->q.stream);
    Py_VISIT(self->type.object);
    Py_VISIT(self->type.stream);

    return 0;
}

static int SVF_clear(SVF *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_svf_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->q);
    Asig_ClearParameter(&self->type);
    Py_CLEAR(self->server);

    return 0;
}

static void SVF_dealloc(SVF *self)
{
    pyo_GC_UNTRACK(self);
    SVF_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *SVF_getServer(SVF *self)
{
    GET_SERVER
}

static PyObject *SVF_getStream(SVF *self)
{
    GET_STREAM
}

static PyObject *SVF_play(SVF *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *SVF_stop(SVF *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *SVF_setMul(SVF *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *SVF_setAdd(SVF *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SVF_setDiv(SVF *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *SVF_setSub(SVF *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SVF_multiply(SVF *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *SVF_add(SVF *self, PyObject *arg)
{
    ADD
}

static PyObject *SVF_sub(SVF *self, PyObject *arg)
{
    SUB
}

static PyObject *SVF_div(SVF *self, PyObject *arg)
{
    DIV
}

static PyObject *SVF_inplace_multiply(SVF *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *SVF_inplace_add(SVF *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *SVF_inplace_sub(SVF *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *SVF_inplace_div(SVF *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *SVF_get_mul(SVF *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int SVF_set_mul(SVF *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = SVF_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *SVF_get_add(SVF *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int SVF_set_add(SVF *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = SVF_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *SVF_out(SVF *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void SVF_apply_freq(void *object, double value, const asig_stream *source)
{
    filter_error(asig_svf_set_freq(object, value, source));
}

static PyObject *SVF_setFreq(SVF *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, SVF_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *SVF_get_freq(SVF *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int SVF_set_freq(SVF *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = SVF_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void SVF_apply_q(void *object, double value, const asig_stream *source)
{
    filter_error(asig_svf_set_q(object, value, source));
}

static PyObject *SVF_setQ(SVF *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->q, SVF_apply_q, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *SVF_get_q(SVF *self, void *closure)
{
    return Asig_GetParameter(&self->q, self->dsp.q);
}

static int SVF_set_q(SVF *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete q.");

        return -1;
    }

    PyObject *result = SVF_setQ(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void SVF_apply_type(void *object, double value, const asig_stream *source)
{
    filter_error(asig_svf_set_type(object, value, source));
}

static PyObject *SVF_setType(SVF *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->type, SVF_apply_type, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *SVF_get_type(SVF *self, void *closure)
{
    return Asig_GetParameter(&self->type, self->dsp.type);
}

static int SVF_set_type(SVF *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete type.");

        return -1;
    }

    PyObject *result = SVF_setType(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SVF_get_input(SVF *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int SVF_set_input(SVF *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_svf_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *SVF_setInput(SVF *self, PyObject *arg)
{
    if (SVF_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *SVF_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *freq = NULL;
    PyObject *q = NULL;
    PyObject *type = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq", "q", "type", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOOO",
        keywords,
        &input,
        &freq,
        &q,
        &type,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    SVF *self = (SVF *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_svf_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(SVF_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (q)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setQ", q);
    }

    if (type)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setType", type);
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

/* Native-backed properties and immutable binding identities for SVF. */
static PyGetSetDef SVF_getset[] = {
    {"input", (getter)SVF_get_input, (setter)SVF_set_input, NULL, NULL},
    {"freq", (getter)SVF_get_freq, (setter)SVF_set_freq, NULL, NULL},
    {"q", (getter)SVF_get_q, (setter)SVF_set_q, NULL, NULL},
    {"type", (getter)SVF_get_type, (setter)SVF_set_type, NULL, NULL},
    {"mul", (getter)SVF_get_mul, (setter)SVF_set_mul, NULL, NULL},
    {"add", (getter)SVF_get_add, (setter)SVF_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for SVF. */
static PyMemberDef SVF_members[] = {
    {"server", T_OBJECT_EX, offsetof(SVF, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(SVF, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for SVF. */
static PyMethodDef SVF_methods[] = {
    {"getServer", (PyCFunction)SVF_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)SVF_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)SVF_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)SVF_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)SVF_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)SVF_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)SVF_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)SVF_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)SVF_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)SVF_setInput, METH_O, "setInput."},
    {"setFreq", (PyCFunction)SVF_setFreq, METH_O, "setFreq."},
    {"setQ", (PyCFunction)SVF_setQ, METH_O, "setQ."},
    {"setType", (PyCFunction)SVF_setType, METH_O, "setType."},
    {NULL}
};

/* Python heap type slots for SVF. */
static PyType_Slot SVFType_slots[] = {
    {Py_tp_doc, "SVF objects. Generates a state variable filter."},
    {Py_tp_dealloc, SVF_dealloc},
    {Py_tp_traverse, SVF_traverse},
    {Py_tp_clear, SVF_clear},
    {Py_tp_methods, SVF_methods},
    {Py_tp_members, SVF_members},
    {Py_tp_getset, SVF_getset},
    {Py_tp_new, SVF_new},
    {Py_nb_multiply, SVF_multiply},
    {Py_nb_add, SVF_add},
    {Py_nb_subtract, SVF_sub},
    {Py_nb_true_divide, SVF_div},
    {Py_nb_inplace_multiply, SVF_inplace_multiply},
    {Py_nb_inplace_add, SVF_inplace_add},
    {Py_nb_inplace_subtract, SVF_inplace_sub},
    {Py_nb_inplace_true_divide, SVF_inplace_div},
    {0, NULL}
};

/* Python heap type specification for SVF. */
static PyType_Spec SVFType_spec = {
    "_pyo.SVF_base", sizeof(SVF), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, SVFType_slots
};

PyTypeObject *PyoCreateSVFType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SVFType_spec, NULL);
}

/* Python source owners and concrete native SVF2 state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter freq;
    AsigParameter shelf;
    AsigParameter q;
    AsigParameter type;
    asig_svf2 dsp;
} SVF2;

static void SVF2_compute(SVF2 *self)
{
    asig_svf2_process(&self->dsp);
}

static int SVF2_traverse(SVF2 *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->shelf.object);
    Py_VISIT(self->shelf.stream);
    Py_VISIT(self->q.object);
    Py_VISIT(self->q.stream);
    Py_VISIT(self->type.object);
    Py_VISIT(self->type.stream);

    return 0;
}

static int SVF2_clear(SVF2 *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_svf2_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->shelf);
    Asig_ClearParameter(&self->q);
    Asig_ClearParameter(&self->type);
    Py_CLEAR(self->server);

    return 0;
}

static void SVF2_dealloc(SVF2 *self)
{
    pyo_GC_UNTRACK(self);
    SVF2_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *SVF2_getServer(SVF2 *self)
{
    GET_SERVER
}

static PyObject *SVF2_getStream(SVF2 *self)
{
    GET_STREAM
}

static PyObject *SVF2_play(SVF2 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *SVF2_stop(SVF2 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *SVF2_setMul(SVF2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *SVF2_setAdd(SVF2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SVF2_setDiv(SVF2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *SVF2_setSub(SVF2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SVF2_multiply(SVF2 *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *SVF2_add(SVF2 *self, PyObject *arg)
{
    ADD
}

static PyObject *SVF2_sub(SVF2 *self, PyObject *arg)
{
    SUB
}

static PyObject *SVF2_div(SVF2 *self, PyObject *arg)
{
    DIV
}

static PyObject *SVF2_inplace_multiply(SVF2 *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *SVF2_inplace_add(SVF2 *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *SVF2_inplace_sub(SVF2 *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *SVF2_inplace_div(SVF2 *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *SVF2_get_mul(SVF2 *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int SVF2_set_mul(SVF2 *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = SVF2_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *SVF2_get_add(SVF2 *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int SVF2_set_add(SVF2 *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = SVF2_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *SVF2_out(SVF2 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void SVF2_apply_freq(void *object, double value, const asig_stream *source)
{
    filter_error(asig_svf2_set_freq(object, value, source));
}

static PyObject *SVF2_setFreq(SVF2 *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, SVF2_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *SVF2_get_freq(SVF2 *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int SVF2_set_freq(SVF2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = SVF2_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void SVF2_apply_shelf(void *object, double value, const asig_stream *source)
{
    filter_error(asig_svf2_set_shelf(object, value, source));
}

static PyObject *SVF2_setShelf(SVF2 *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->shelf, SVF2_apply_shelf, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *SVF2_get_shelf(SVF2 *self, void *closure)
{
    return Asig_GetParameter(&self->shelf, self->dsp.shelf);
}

static int SVF2_set_shelf(SVF2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete shelf.");

        return -1;
    }

    PyObject *result = SVF2_setShelf(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void SVF2_apply_q(void *object, double value, const asig_stream *source)
{
    filter_error(asig_svf2_set_q(object, value, source));
}

static PyObject *SVF2_setQ(SVF2 *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->q, SVF2_apply_q, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *SVF2_get_q(SVF2 *self, void *closure)
{
    return Asig_GetParameter(&self->q, self->dsp.q);
}

static int SVF2_set_q(SVF2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete q.");

        return -1;
    }

    PyObject *result = SVF2_setQ(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void SVF2_apply_type(void *object, double value, const asig_stream *source)
{
    filter_error(asig_svf2_set_type(object, value, source));
}

static PyObject *SVF2_setType(SVF2 *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->type, SVF2_apply_type, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *SVF2_get_type(SVF2 *self, void *closure)
{
    return Asig_GetParameter(&self->type, self->dsp.type);
}

static int SVF2_set_type(SVF2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete type.");

        return -1;
    }

    PyObject *result = SVF2_setType(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SVF2_get_input(SVF2 *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int SVF2_set_input(SVF2 *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_svf2_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *SVF2_setInput(SVF2 *self, PyObject *arg)
{
    if (SVF2_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *SVF2_setOrder(SVF2 *self, PyObject *arg)
{
    if (!PyList_Check(arg))
    {
        PyErr_SetString(PyExc_TypeError, "Order must be a list of response indices.");

        return NULL;
    }

    Py_ssize_t count = PyList_GET_SIZE(arg);
    if (count > 10)
    {
        count = 10;
    }

    int order[10];
    for (Py_ssize_t i = 0; i < count; i++)
    {
        if (filter_int(PyList_GET_ITEM(arg, i), &order[i]) < 0)
        {
            return NULL;
        }
    }

    if (filter_error(asig_svf2_set_order(&self->dsp, order, (size_t)count)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *SVF2_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *freq = NULL;
    PyObject *q = NULL;
    PyObject *shelf = NULL;
    PyObject *type = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq", "q", "shelf", "type", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOOOO",
        keywords,
        &input,
        &freq,
        &q,
        &shelf,
        &type,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    SVF2 *self = (SVF2 *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_svf2_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(SVF2_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (shelf)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setShelf", shelf);
    }

    if (q)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setQ", q);
    }

    if (type)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setType", type);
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

/* Native-backed properties and immutable binding identities for SVF2. */
static PyGetSetDef SVF2_getset[] = {
    {"input", (getter)SVF2_get_input, (setter)SVF2_set_input, NULL, NULL},
    {"freq", (getter)SVF2_get_freq, (setter)SVF2_set_freq, NULL, NULL},
    {"shelf", (getter)SVF2_get_shelf, (setter)SVF2_set_shelf, NULL, NULL},
    {"q", (getter)SVF2_get_q, (setter)SVF2_set_q, NULL, NULL},
    {"type", (getter)SVF2_get_type, (setter)SVF2_set_type, NULL, NULL},
    {"mul", (getter)SVF2_get_mul, (setter)SVF2_set_mul, NULL, NULL},
    {"add", (getter)SVF2_get_add, (setter)SVF2_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for SVF2. */
static PyMemberDef SVF2_members[] = {
    {"server", T_OBJECT_EX, offsetof(SVF2, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(SVF2, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for SVF2. */
static PyMethodDef SVF2_methods[] = {
    {"getServer", (PyCFunction)SVF2_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)SVF2_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)SVF2_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)SVF2_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)SVF2_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)SVF2_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)SVF2_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)SVF2_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)SVF2_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)SVF2_setInput, METH_O, "setInput."},
    {"setFreq", (PyCFunction)SVF2_setFreq, METH_O, "setFreq."},
    {"setShelf", (PyCFunction)SVF2_setShelf, METH_O, "setShelf."},
    {"setQ", (PyCFunction)SVF2_setQ, METH_O, "setQ."},
    {"setType", (PyCFunction)SVF2_setType, METH_O, "setType."},
    {"setOrder", (PyCFunction)SVF2_setOrder, METH_O, "setOrder."},
    {NULL}
};

/* Python heap type slots for SVF2. */
static PyType_Slot SVF2Type_slots[] = {
    {Py_tp_doc, "SVF2 objects. Generates a state variable filter."},
    {Py_tp_dealloc, SVF2_dealloc},
    {Py_tp_traverse, SVF2_traverse},
    {Py_tp_clear, SVF2_clear},
    {Py_tp_methods, SVF2_methods},
    {Py_tp_members, SVF2_members},
    {Py_tp_getset, SVF2_getset},
    {Py_tp_new, SVF2_new},
    {Py_nb_multiply, SVF2_multiply},
    {Py_nb_add, SVF2_add},
    {Py_nb_subtract, SVF2_sub},
    {Py_nb_true_divide, SVF2_div},
    {Py_nb_inplace_multiply, SVF2_inplace_multiply},
    {Py_nb_inplace_add, SVF2_inplace_add},
    {Py_nb_inplace_subtract, SVF2_inplace_sub},
    {Py_nb_inplace_true_divide, SVF2_inplace_div},
    {0, NULL}
};

/* Python heap type specification for SVF2. */
static PyType_Spec SVF2Type_spec = {
    "_pyo.SVF2_base", sizeof(SVF2), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, SVF2Type_slots
};

PyTypeObject *PyoCreateSVF2Type(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SVF2Type_spec, NULL);
}

/* Python source owners and concrete native Average state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    asig_average dsp;
} Average;

static void Average_compute(Average *self)
{
    asig_average_process(&self->dsp);
}

static int Average_traverse(Average *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);

    return 0;
}

static int Average_clear(Average *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_average_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Py_CLEAR(self->server);

    return 0;
}

static void Average_dealloc(Average *self)
{
    pyo_GC_UNTRACK(self);
    Average_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Average_getServer(Average *self)
{
    GET_SERVER
}

static PyObject *Average_getStream(Average *self)
{
    GET_STREAM
}

static PyObject *Average_play(Average *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Average_stop(Average *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Average_setMul(Average *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Average_setAdd(Average *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Average_setDiv(Average *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Average_setSub(Average *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Average_multiply(Average *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Average_add(Average *self, PyObject *arg)
{
    ADD
}

static PyObject *Average_sub(Average *self, PyObject *arg)
{
    SUB
}

static PyObject *Average_div(Average *self, PyObject *arg)
{
    DIV
}

static PyObject *Average_inplace_multiply(Average *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Average_inplace_add(Average *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Average_inplace_sub(Average *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Average_inplace_div(Average *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Average_get_mul(Average *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Average_set_mul(Average *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Average_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Average_get_add(Average *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Average_set_add(Average *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Average_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Average_out(Average *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Average_get_input(Average *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int Average_set_input(Average *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_average_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *Average_setInput(Average *self, PyObject *arg)
{
    if (Average_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Average_setSize(Average *self, PyObject *arg)
{
    int value;
    if (filter_int(arg, &value) < 0 || filter_error(asig_average_set_size(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Average_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    int size = 10;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "size", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|iOO",
        keywords,
        &input,
        &size,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Average *self = (Average *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_average_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        size,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Average_compute));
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

/* Native-backed properties and immutable binding identities for Average. */
static PyGetSetDef Average_getset[] = {
    {"input", (getter)Average_get_input, (setter)Average_set_input, NULL, NULL},
    {"mul", (getter)Average_get_mul, (setter)Average_set_mul, NULL, NULL},
    {"add", (getter)Average_get_add, (setter)Average_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Average. */
static PyMemberDef Average_members[] = {
    {"server", T_OBJECT_EX, offsetof(Average, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Average, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Average. */
static PyMethodDef Average_methods[] = {
    {"getServer", (PyCFunction)Average_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Average_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Average_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Average_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Average_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Average_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Average_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)Average_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)Average_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)Average_setInput, METH_O, "setInput."},
    {"setSize", (PyCFunction)Average_setSize, METH_O, "setSize."},
    {NULL}
};

/* Python heap type slots for Average. */
static PyType_Slot AverageType_slots[] = {
    {Py_tp_doc, "Average objects. Moving average filter."},
    {Py_tp_dealloc, Average_dealloc},
    {Py_tp_traverse, Average_traverse},
    {Py_tp_clear, Average_clear},
    {Py_tp_methods, Average_methods},
    {Py_tp_members, Average_members},
    {Py_tp_getset, Average_getset},
    {Py_tp_new, Average_new},
    {Py_nb_multiply, Average_multiply},
    {Py_nb_add, Average_add},
    {Py_nb_subtract, Average_sub},
    {Py_nb_true_divide, Average_div},
    {Py_nb_inplace_multiply, Average_inplace_multiply},
    {Py_nb_inplace_add, Average_inplace_add},
    {Py_nb_inplace_subtract, Average_inplace_sub},
    {Py_nb_inplace_true_divide, Average_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Average. */
static PyType_Spec AverageType_spec = {
    "_pyo.Average_base", sizeof(Average), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, AverageType_slots
};

PyTypeObject *PyoCreateAverageType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &AverageType_spec, NULL);
}

/* Python source owners and concrete native Reson state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter freq;
    AsigParameter q;
    asig_reson dsp;
} Reson;

static void Reson_compute(Reson *self)
{
    asig_reson_process(&self->dsp);
}

static int Reson_traverse(Reson *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->q.object);
    Py_VISIT(self->q.stream);

    return 0;
}

static int Reson_clear(Reson *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_reson_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->q);
    Py_CLEAR(self->server);

    return 0;
}

static void Reson_dealloc(Reson *self)
{
    pyo_GC_UNTRACK(self);
    Reson_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Reson_getServer(Reson *self)
{
    GET_SERVER
}

static PyObject *Reson_getStream(Reson *self)
{
    GET_STREAM
}

static PyObject *Reson_play(Reson *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Reson_stop(Reson *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Reson_setMul(Reson *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Reson_setAdd(Reson *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Reson_setDiv(Reson *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Reson_setSub(Reson *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Reson_multiply(Reson *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Reson_add(Reson *self, PyObject *arg)
{
    ADD
}

static PyObject *Reson_sub(Reson *self, PyObject *arg)
{
    SUB
}

static PyObject *Reson_div(Reson *self, PyObject *arg)
{
    DIV
}

static PyObject *Reson_inplace_multiply(Reson *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Reson_inplace_add(Reson *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Reson_inplace_sub(Reson *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Reson_inplace_div(Reson *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Reson_get_mul(Reson *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Reson_set_mul(Reson *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Reson_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Reson_get_add(Reson *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Reson_set_add(Reson *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Reson_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Reson_out(Reson *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Reson_apply_freq(void *object, double value, const asig_stream *source)
{
    filter_error(asig_reson_set_freq(object, value, source));
}

static PyObject *Reson_setFreq(Reson *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, Reson_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Reson_get_freq(Reson *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int Reson_set_freq(Reson *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = Reson_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Reson_apply_q(void *object, double value, const asig_stream *source)
{
    filter_error(asig_reson_set_q(object, value, source));
}

static PyObject *Reson_setQ(Reson *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->q, Reson_apply_q, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Reson_get_q(Reson *self, void *closure)
{
    return Asig_GetParameter(&self->q, self->dsp.q);
}

static int Reson_set_q(Reson *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete q.");

        return -1;
    }

    PyObject *result = Reson_setQ(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Reson_get_input(Reson *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int Reson_set_input(Reson *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_reson_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *Reson_setInput(Reson *self, PyObject *arg)
{
    if (Reson_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Reson_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *freq = NULL;
    PyObject *q = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq", "q", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOO",
        keywords,
        &input,
        &freq,
        &q,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Reson *self = (Reson *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_reson_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Reson_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (q)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setQ", q);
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

/* Native-backed properties and immutable binding identities for Reson. */
static PyGetSetDef Reson_getset[] = {
    {"input", (getter)Reson_get_input, (setter)Reson_set_input, NULL, NULL},
    {"freq", (getter)Reson_get_freq, (setter)Reson_set_freq, NULL, NULL},
    {"q", (getter)Reson_get_q, (setter)Reson_set_q, NULL, NULL},
    {"mul", (getter)Reson_get_mul, (setter)Reson_set_mul, NULL, NULL},
    {"add", (getter)Reson_get_add, (setter)Reson_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Reson. */
static PyMemberDef Reson_members[] = {
    {"server", T_OBJECT_EX, offsetof(Reson, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Reson, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Reson. */
static PyMethodDef Reson_methods[] = {
    {"getServer", (PyCFunction)Reson_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Reson_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Reson_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Reson_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Reson_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Reson_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Reson_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)Reson_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)Reson_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)Reson_setInput, METH_O, "setInput."},
    {"setFreq", (PyCFunction)Reson_setFreq, METH_O, "setFreq."},
    {"setQ", (PyCFunction)Reson_setQ, METH_O, "setQ."},
    {NULL}
};

/* Python heap type slots for Reson. */
static PyType_Slot ResonType_slots[] = {
    {Py_tp_doc, "Reson objects. Second-order resonant bandpass filter."},
    {Py_tp_dealloc, Reson_dealloc},
    {Py_tp_traverse, Reson_traverse},
    {Py_tp_clear, Reson_clear},
    {Py_tp_methods, Reson_methods},
    {Py_tp_members, Reson_members},
    {Py_tp_getset, Reson_getset},
    {Py_tp_new, Reson_new},
    {Py_nb_multiply, Reson_multiply},
    {Py_nb_add, Reson_add},
    {Py_nb_subtract, Reson_sub},
    {Py_nb_true_divide, Reson_div},
    {Py_nb_inplace_multiply, Reson_inplace_multiply},
    {Py_nb_inplace_add, Reson_inplace_add},
    {Py_nb_inplace_subtract, Reson_inplace_sub},
    {Py_nb_inplace_true_divide, Reson_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Reson. */
static PyType_Spec ResonType_spec = {
    "_pyo.Reson_base", sizeof(Reson), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, ResonType_slots
};

PyTypeObject *PyoCreateResonType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ResonType_spec, NULL);
}

/* Python source owners and concrete native Resonx state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter freq;
    AsigParameter q;
    asig_resonx dsp;
} Resonx;

static void Resonx_compute(Resonx *self)
{
    asig_resonx_process(&self->dsp);
}

static int Resonx_traverse(Resonx *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->q.object);
    Py_VISIT(self->q.stream);

    return 0;
}

static int Resonx_clear(Resonx *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_resonx_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->q);
    Py_CLEAR(self->server);

    return 0;
}

static void Resonx_dealloc(Resonx *self)
{
    pyo_GC_UNTRACK(self);
    Resonx_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Resonx_getServer(Resonx *self)
{
    GET_SERVER
}

static PyObject *Resonx_getStream(Resonx *self)
{
    GET_STREAM
}

static PyObject *Resonx_play(Resonx *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Resonx_stop(Resonx *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Resonx_setMul(Resonx *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Resonx_setAdd(Resonx *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Resonx_setDiv(Resonx *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Resonx_setSub(Resonx *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Resonx_multiply(Resonx *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Resonx_add(Resonx *self, PyObject *arg)
{
    ADD
}

static PyObject *Resonx_sub(Resonx *self, PyObject *arg)
{
    SUB
}

static PyObject *Resonx_div(Resonx *self, PyObject *arg)
{
    DIV
}

static PyObject *Resonx_inplace_multiply(Resonx *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Resonx_inplace_add(Resonx *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Resonx_inplace_sub(Resonx *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Resonx_inplace_div(Resonx *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Resonx_get_mul(Resonx *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Resonx_set_mul(Resonx *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Resonx_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Resonx_get_add(Resonx *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Resonx_set_add(Resonx *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Resonx_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Resonx_out(Resonx *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Resonx_apply_freq(void *object, double value, const asig_stream *source)
{
    filter_error(asig_resonx_set_freq(object, value, source));
}

static PyObject *Resonx_setFreq(Resonx *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, Resonx_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Resonx_get_freq(Resonx *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int Resonx_set_freq(Resonx *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = Resonx_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Resonx_apply_q(void *object, double value, const asig_stream *source)
{
    filter_error(asig_resonx_set_q(object, value, source));
}

static PyObject *Resonx_setQ(Resonx *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->q, Resonx_apply_q, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Resonx_get_q(Resonx *self, void *closure)
{
    return Asig_GetParameter(&self->q, self->dsp.q);
}

static int Resonx_set_q(Resonx *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete q.");

        return -1;
    }

    PyObject *result = Resonx_setQ(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Resonx_get_input(Resonx *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int Resonx_set_input(Resonx *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_resonx_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *Resonx_setInput(Resonx *self, PyObject *arg)
{
    if (Resonx_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Resonx_setStages(Resonx *self, PyObject *arg)
{
    int value;
    if (filter_int(arg, &value) < 0 || filter_error(asig_resonx_set_stages(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Resonx_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *freq = NULL;
    PyObject *q = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    int stages = 4;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq", "q", "stages", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOiOO",
        keywords,
        &input,
        &freq,
        &q,
        &stages,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Resonx *self = (Resonx *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_resonx_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        stages,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Resonx_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (q)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setQ", q);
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

/* Native-backed properties and immutable binding identities for Resonx. */
static PyGetSetDef Resonx_getset[] = {
    {"input", (getter)Resonx_get_input, (setter)Resonx_set_input, NULL, NULL},
    {"freq", (getter)Resonx_get_freq, (setter)Resonx_set_freq, NULL, NULL},
    {"q", (getter)Resonx_get_q, (setter)Resonx_set_q, NULL, NULL},
    {"mul", (getter)Resonx_get_mul, (setter)Resonx_set_mul, NULL, NULL},
    {"add", (getter)Resonx_get_add, (setter)Resonx_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Resonx. */
static PyMemberDef Resonx_members[] = {
    {"server", T_OBJECT_EX, offsetof(Resonx, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Resonx, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Resonx. */
static PyMethodDef Resonx_methods[] = {
    {"getServer", (PyCFunction)Resonx_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Resonx_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Resonx_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Resonx_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Resonx_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Resonx_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Resonx_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)Resonx_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)Resonx_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)Resonx_setInput, METH_O, "setInput."},
    {"setFreq", (PyCFunction)Resonx_setFreq, METH_O, "setFreq."},
    {"setQ", (PyCFunction)Resonx_setQ, METH_O, "setQ."},
    {"setStages", (PyCFunction)Resonx_setStages, METH_O, "setStages."},
    {NULL}
};

/* Python heap type slots for Resonx. */
static PyType_Slot ResonxType_slots[] = {
    {Py_tp_doc, "Resonx objects. Cascade of second-order Resonant bandpass filter."},
    {Py_tp_dealloc, Resonx_dealloc},
    {Py_tp_traverse, Resonx_traverse},
    {Py_tp_clear, Resonx_clear},
    {Py_tp_methods, Resonx_methods},
    {Py_tp_members, Resonx_members},
    {Py_tp_getset, Resonx_getset},
    {Py_tp_new, Resonx_new},
    {Py_nb_multiply, Resonx_multiply},
    {Py_nb_add, Resonx_add},
    {Py_nb_subtract, Resonx_sub},
    {Py_nb_true_divide, Resonx_div},
    {Py_nb_inplace_multiply, Resonx_inplace_multiply},
    {Py_nb_inplace_add, Resonx_inplace_add},
    {Py_nb_inplace_subtract, Resonx_inplace_sub},
    {Py_nb_inplace_true_divide, Resonx_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Resonx. */
static PyType_Spec ResonxType_spec = {
    "_pyo.Resonx_base", sizeof(Resonx), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, ResonxType_slots
};

PyTypeObject *PyoCreateResonxType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ResonxType_spec, NULL);
}

/* Python source owners and concrete native ButLP state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter freq;
    asig_but_lp dsp;
} ButLP;

static void ButLP_compute(ButLP *self)
{
    asig_but_lp_process(&self->dsp);
}

static int ButLP_traverse(ButLP *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);

    return 0;
}

static int ButLP_clear(ButLP *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_but_lp_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->freq);
    Py_CLEAR(self->server);

    return 0;
}

static void ButLP_dealloc(ButLP *self)
{
    pyo_GC_UNTRACK(self);
    ButLP_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *ButLP_getServer(ButLP *self)
{
    GET_SERVER
}

static PyObject *ButLP_getStream(ButLP *self)
{
    GET_STREAM
}

static PyObject *ButLP_play(ButLP *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *ButLP_stop(ButLP *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *ButLP_setMul(ButLP *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *ButLP_setAdd(ButLP *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *ButLP_setDiv(ButLP *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *ButLP_setSub(ButLP *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *ButLP_multiply(ButLP *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *ButLP_add(ButLP *self, PyObject *arg)
{
    ADD
}

static PyObject *ButLP_sub(ButLP *self, PyObject *arg)
{
    SUB
}

static PyObject *ButLP_div(ButLP *self, PyObject *arg)
{
    DIV
}

static PyObject *ButLP_inplace_multiply(ButLP *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *ButLP_inplace_add(ButLP *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *ButLP_inplace_sub(ButLP *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *ButLP_inplace_div(ButLP *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *ButLP_get_mul(ButLP *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int ButLP_set_mul(ButLP *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = ButLP_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *ButLP_get_add(ButLP *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int ButLP_set_add(ButLP *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = ButLP_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *ButLP_out(ButLP *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void ButLP_apply_freq(void *object, double value, const asig_stream *source)
{
    filter_error(asig_but_lp_set_freq(object, value, source));
}

static PyObject *ButLP_setFreq(ButLP *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, ButLP_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *ButLP_get_freq(ButLP *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int ButLP_set_freq(ButLP *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = ButLP_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *ButLP_get_input(ButLP *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int ButLP_set_input(ButLP *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_but_lp_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *ButLP_setInput(ButLP *self, PyObject *arg)
{
    if (ButLP_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *ButLP_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *freq = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOO",
        keywords,
        &input,
        &freq,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    ButLP *self = (ButLP *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_but_lp_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(ButLP_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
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

/* Native-backed properties and immutable binding identities for ButLP. */
static PyGetSetDef ButLP_getset[] = {
    {"input", (getter)ButLP_get_input, (setter)ButLP_set_input, NULL, NULL},
    {"freq", (getter)ButLP_get_freq, (setter)ButLP_set_freq, NULL, NULL},
    {"mul", (getter)ButLP_get_mul, (setter)ButLP_set_mul, NULL, NULL},
    {"add", (getter)ButLP_get_add, (setter)ButLP_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for ButLP. */
static PyMemberDef ButLP_members[] = {
    {"server", T_OBJECT_EX, offsetof(ButLP, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(ButLP, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for ButLP. */
static PyMethodDef ButLP_methods[] = {
    {"getServer", (PyCFunction)ButLP_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)ButLP_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)ButLP_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)ButLP_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)ButLP_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)ButLP_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)ButLP_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)ButLP_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)ButLP_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)ButLP_setInput, METH_O, "setInput."},
    {"setFreq", (PyCFunction)ButLP_setFreq, METH_O, "setFreq."},
    {NULL}
};

/* Python heap type slots for ButLP. */
static PyType_Slot ButLPType_slots[] = {
    {Py_tp_doc, "ButLP objects. Second-order Butterworth lowpass filter."},
    {Py_tp_dealloc, ButLP_dealloc},
    {Py_tp_traverse, ButLP_traverse},
    {Py_tp_clear, ButLP_clear},
    {Py_tp_methods, ButLP_methods},
    {Py_tp_members, ButLP_members},
    {Py_tp_getset, ButLP_getset},
    {Py_tp_new, ButLP_new},
    {Py_nb_multiply, ButLP_multiply},
    {Py_nb_add, ButLP_add},
    {Py_nb_subtract, ButLP_sub},
    {Py_nb_true_divide, ButLP_div},
    {Py_nb_inplace_multiply, ButLP_inplace_multiply},
    {Py_nb_inplace_add, ButLP_inplace_add},
    {Py_nb_inplace_subtract, ButLP_inplace_sub},
    {Py_nb_inplace_true_divide, ButLP_inplace_div},
    {0, NULL}
};

/* Python heap type specification for ButLP. */
static PyType_Spec ButLPType_spec = {
    "_pyo.ButLP_base", sizeof(ButLP), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, ButLPType_slots
};

PyTypeObject *PyoCreateButLPType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ButLPType_spec, NULL);
}

/* Python source owners and concrete native ButHP state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter freq;
    asig_but_hp dsp;
} ButHP;

static void ButHP_compute(ButHP *self)
{
    asig_but_hp_process(&self->dsp);
}

static int ButHP_traverse(ButHP *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);

    return 0;
}

static int ButHP_clear(ButHP *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_but_hp_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->freq);
    Py_CLEAR(self->server);

    return 0;
}

static void ButHP_dealloc(ButHP *self)
{
    pyo_GC_UNTRACK(self);
    ButHP_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *ButHP_getServer(ButHP *self)
{
    GET_SERVER
}

static PyObject *ButHP_getStream(ButHP *self)
{
    GET_STREAM
}

static PyObject *ButHP_play(ButHP *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *ButHP_stop(ButHP *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *ButHP_setMul(ButHP *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *ButHP_setAdd(ButHP *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *ButHP_setDiv(ButHP *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *ButHP_setSub(ButHP *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *ButHP_multiply(ButHP *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *ButHP_add(ButHP *self, PyObject *arg)
{
    ADD
}

static PyObject *ButHP_sub(ButHP *self, PyObject *arg)
{
    SUB
}

static PyObject *ButHP_div(ButHP *self, PyObject *arg)
{
    DIV
}

static PyObject *ButHP_inplace_multiply(ButHP *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *ButHP_inplace_add(ButHP *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *ButHP_inplace_sub(ButHP *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *ButHP_inplace_div(ButHP *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *ButHP_get_mul(ButHP *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int ButHP_set_mul(ButHP *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = ButHP_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *ButHP_get_add(ButHP *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int ButHP_set_add(ButHP *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = ButHP_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *ButHP_out(ButHP *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void ButHP_apply_freq(void *object, double value, const asig_stream *source)
{
    filter_error(asig_but_hp_set_freq(object, value, source));
}

static PyObject *ButHP_setFreq(ButHP *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, ButHP_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *ButHP_get_freq(ButHP *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int ButHP_set_freq(ButHP *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = ButHP_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *ButHP_get_input(ButHP *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int ButHP_set_input(ButHP *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_but_hp_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *ButHP_setInput(ButHP *self, PyObject *arg)
{
    if (ButHP_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *ButHP_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *freq = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOO",
        keywords,
        &input,
        &freq,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    ButHP *self = (ButHP *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_but_hp_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(ButHP_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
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

/* Native-backed properties and immutable binding identities for ButHP. */
static PyGetSetDef ButHP_getset[] = {
    {"input", (getter)ButHP_get_input, (setter)ButHP_set_input, NULL, NULL},
    {"freq", (getter)ButHP_get_freq, (setter)ButHP_set_freq, NULL, NULL},
    {"mul", (getter)ButHP_get_mul, (setter)ButHP_set_mul, NULL, NULL},
    {"add", (getter)ButHP_get_add, (setter)ButHP_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for ButHP. */
static PyMemberDef ButHP_members[] = {
    {"server", T_OBJECT_EX, offsetof(ButHP, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(ButHP, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for ButHP. */
static PyMethodDef ButHP_methods[] = {
    {"getServer", (PyCFunction)ButHP_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)ButHP_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)ButHP_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)ButHP_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)ButHP_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)ButHP_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)ButHP_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)ButHP_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)ButHP_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)ButHP_setInput, METH_O, "setInput."},
    {"setFreq", (PyCFunction)ButHP_setFreq, METH_O, "setFreq."},
    {NULL}
};

/* Python heap type slots for ButHP. */
static PyType_Slot ButHPType_slots[] = {
    {Py_tp_doc, "ButHP objects. Second-order Butterworth highpass filter."},
    {Py_tp_dealloc, ButHP_dealloc},
    {Py_tp_traverse, ButHP_traverse},
    {Py_tp_clear, ButHP_clear},
    {Py_tp_methods, ButHP_methods},
    {Py_tp_members, ButHP_members},
    {Py_tp_getset, ButHP_getset},
    {Py_tp_new, ButHP_new},
    {Py_nb_multiply, ButHP_multiply},
    {Py_nb_add, ButHP_add},
    {Py_nb_subtract, ButHP_sub},
    {Py_nb_true_divide, ButHP_div},
    {Py_nb_inplace_multiply, ButHP_inplace_multiply},
    {Py_nb_inplace_add, ButHP_inplace_add},
    {Py_nb_inplace_subtract, ButHP_inplace_sub},
    {Py_nb_inplace_true_divide, ButHP_inplace_div},
    {0, NULL}
};

/* Python heap type specification for ButHP. */
static PyType_Spec ButHPType_spec = {
    "_pyo.ButHP_base", sizeof(ButHP), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, ButHPType_slots
};

PyTypeObject *PyoCreateButHPType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ButHPType_spec, NULL);
}

/* Python source owners and concrete native ButBP state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter freq;
    AsigParameter q;
    asig_but_bp dsp;
} ButBP;

static void ButBP_compute(ButBP *self)
{
    asig_but_bp_process(&self->dsp);
}

static int ButBP_traverse(ButBP *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->q.object);
    Py_VISIT(self->q.stream);

    return 0;
}

static int ButBP_clear(ButBP *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_but_bp_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->q);
    Py_CLEAR(self->server);

    return 0;
}

static void ButBP_dealloc(ButBP *self)
{
    pyo_GC_UNTRACK(self);
    ButBP_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *ButBP_getServer(ButBP *self)
{
    GET_SERVER
}

static PyObject *ButBP_getStream(ButBP *self)
{
    GET_STREAM
}

static PyObject *ButBP_play(ButBP *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *ButBP_stop(ButBP *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *ButBP_setMul(ButBP *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *ButBP_setAdd(ButBP *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *ButBP_setDiv(ButBP *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *ButBP_setSub(ButBP *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *ButBP_multiply(ButBP *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *ButBP_add(ButBP *self, PyObject *arg)
{
    ADD
}

static PyObject *ButBP_sub(ButBP *self, PyObject *arg)
{
    SUB
}

static PyObject *ButBP_div(ButBP *self, PyObject *arg)
{
    DIV
}

static PyObject *ButBP_inplace_multiply(ButBP *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *ButBP_inplace_add(ButBP *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *ButBP_inplace_sub(ButBP *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *ButBP_inplace_div(ButBP *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *ButBP_get_mul(ButBP *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int ButBP_set_mul(ButBP *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = ButBP_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *ButBP_get_add(ButBP *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int ButBP_set_add(ButBP *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = ButBP_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *ButBP_out(ButBP *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void ButBP_apply_freq(void *object, double value, const asig_stream *source)
{
    filter_error(asig_but_bp_set_freq(object, value, source));
}

static PyObject *ButBP_setFreq(ButBP *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, ButBP_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *ButBP_get_freq(ButBP *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int ButBP_set_freq(ButBP *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = ButBP_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void ButBP_apply_q(void *object, double value, const asig_stream *source)
{
    filter_error(asig_but_bp_set_q(object, value, source));
}

static PyObject *ButBP_setQ(ButBP *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->q, ButBP_apply_q, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *ButBP_get_q(ButBP *self, void *closure)
{
    return Asig_GetParameter(&self->q, self->dsp.q);
}

static int ButBP_set_q(ButBP *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete q.");

        return -1;
    }

    PyObject *result = ButBP_setQ(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *ButBP_get_input(ButBP *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int ButBP_set_input(ButBP *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_but_bp_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *ButBP_setInput(ButBP *self, PyObject *arg)
{
    if (ButBP_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *ButBP_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *freq = NULL;
    PyObject *q = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq", "q", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOO",
        keywords,
        &input,
        &freq,
        &q,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    ButBP *self = (ButBP *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_but_bp_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(ButBP_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (q)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setQ", q);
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

/* Native-backed properties and immutable binding identities for ButBP. */
static PyGetSetDef ButBP_getset[] = {
    {"input", (getter)ButBP_get_input, (setter)ButBP_set_input, NULL, NULL},
    {"freq", (getter)ButBP_get_freq, (setter)ButBP_set_freq, NULL, NULL},
    {"q", (getter)ButBP_get_q, (setter)ButBP_set_q, NULL, NULL},
    {"mul", (getter)ButBP_get_mul, (setter)ButBP_set_mul, NULL, NULL},
    {"add", (getter)ButBP_get_add, (setter)ButBP_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for ButBP. */
static PyMemberDef ButBP_members[] = {
    {"server", T_OBJECT_EX, offsetof(ButBP, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(ButBP, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for ButBP. */
static PyMethodDef ButBP_methods[] = {
    {"getServer", (PyCFunction)ButBP_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)ButBP_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)ButBP_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)ButBP_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)ButBP_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)ButBP_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)ButBP_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)ButBP_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)ButBP_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)ButBP_setInput, METH_O, "setInput."},
    {"setFreq", (PyCFunction)ButBP_setFreq, METH_O, "setFreq."},
    {"setQ", (PyCFunction)ButBP_setQ, METH_O, "setQ."},
    {NULL}
};

/* Python heap type slots for ButBP. */
static PyType_Slot ButBPType_slots[] = {
    {Py_tp_doc, "ButBP objects. Second-order Butterworth bandpass filter."},
    {Py_tp_dealloc, ButBP_dealloc},
    {Py_tp_traverse, ButBP_traverse},
    {Py_tp_clear, ButBP_clear},
    {Py_tp_methods, ButBP_methods},
    {Py_tp_members, ButBP_members},
    {Py_tp_getset, ButBP_getset},
    {Py_tp_new, ButBP_new},
    {Py_nb_multiply, ButBP_multiply},
    {Py_nb_add, ButBP_add},
    {Py_nb_subtract, ButBP_sub},
    {Py_nb_true_divide, ButBP_div},
    {Py_nb_inplace_multiply, ButBP_inplace_multiply},
    {Py_nb_inplace_add, ButBP_inplace_add},
    {Py_nb_inplace_subtract, ButBP_inplace_sub},
    {Py_nb_inplace_true_divide, ButBP_inplace_div},
    {0, NULL}
};

/* Python heap type specification for ButBP. */
static PyType_Spec ButBPType_spec = {
    "_pyo.ButBP_base", sizeof(ButBP), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, ButBPType_slots
};

PyTypeObject *PyoCreateButBPType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ButBPType_spec, NULL);
}

/* Python source owners and concrete native ButBR state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter freq;
    AsigParameter q;
    asig_but_br dsp;
} ButBR;

static void ButBR_compute(ButBR *self)
{
    asig_but_br_process(&self->dsp);
}

static int ButBR_traverse(ButBR *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->q.object);
    Py_VISIT(self->q.stream);

    return 0;
}

static int ButBR_clear(ButBR *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_but_br_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->q);
    Py_CLEAR(self->server);

    return 0;
}

static void ButBR_dealloc(ButBR *self)
{
    pyo_GC_UNTRACK(self);
    ButBR_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *ButBR_getServer(ButBR *self)
{
    GET_SERVER
}

static PyObject *ButBR_getStream(ButBR *self)
{
    GET_STREAM
}

static PyObject *ButBR_play(ButBR *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *ButBR_stop(ButBR *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *ButBR_setMul(ButBR *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *ButBR_setAdd(ButBR *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *ButBR_setDiv(ButBR *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *ButBR_setSub(ButBR *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *ButBR_multiply(ButBR *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *ButBR_add(ButBR *self, PyObject *arg)
{
    ADD
}

static PyObject *ButBR_sub(ButBR *self, PyObject *arg)
{
    SUB
}

static PyObject *ButBR_div(ButBR *self, PyObject *arg)
{
    DIV
}

static PyObject *ButBR_inplace_multiply(ButBR *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *ButBR_inplace_add(ButBR *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *ButBR_inplace_sub(ButBR *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *ButBR_inplace_div(ButBR *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *ButBR_get_mul(ButBR *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int ButBR_set_mul(ButBR *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = ButBR_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *ButBR_get_add(ButBR *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int ButBR_set_add(ButBR *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = ButBR_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *ButBR_out(ButBR *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void ButBR_apply_freq(void *object, double value, const asig_stream *source)
{
    filter_error(asig_but_br_set_freq(object, value, source));
}

static PyObject *ButBR_setFreq(ButBR *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, ButBR_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *ButBR_get_freq(ButBR *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int ButBR_set_freq(ButBR *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = ButBR_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void ButBR_apply_q(void *object, double value, const asig_stream *source)
{
    filter_error(asig_but_br_set_q(object, value, source));
}

static PyObject *ButBR_setQ(ButBR *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->q, ButBR_apply_q, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *ButBR_get_q(ButBR *self, void *closure)
{
    return Asig_GetParameter(&self->q, self->dsp.q);
}

static int ButBR_set_q(ButBR *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete q.");

        return -1;
    }

    PyObject *result = ButBR_setQ(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *ButBR_get_input(ButBR *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int ButBR_set_input(ButBR *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_but_br_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *ButBR_setInput(ButBR *self, PyObject *arg)
{
    if (ButBR_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *ButBR_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *freq = NULL;
    PyObject *q = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq", "q", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOO",
        keywords,
        &input,
        &freq,
        &q,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    ButBR *self = (ButBR *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_but_br_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(ButBR_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (q)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setQ", q);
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

/* Native-backed properties and immutable binding identities for ButBR. */
static PyGetSetDef ButBR_getset[] = {
    {"input", (getter)ButBR_get_input, (setter)ButBR_set_input, NULL, NULL},
    {"freq", (getter)ButBR_get_freq, (setter)ButBR_set_freq, NULL, NULL},
    {"q", (getter)ButBR_get_q, (setter)ButBR_set_q, NULL, NULL},
    {"mul", (getter)ButBR_get_mul, (setter)ButBR_set_mul, NULL, NULL},
    {"add", (getter)ButBR_get_add, (setter)ButBR_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for ButBR. */
static PyMemberDef ButBR_members[] = {
    {"server", T_OBJECT_EX, offsetof(ButBR, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(ButBR, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for ButBR. */
static PyMethodDef ButBR_methods[] = {
    {"getServer", (PyCFunction)ButBR_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)ButBR_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)ButBR_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)ButBR_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)ButBR_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)ButBR_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)ButBR_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)ButBR_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)ButBR_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)ButBR_setInput, METH_O, "setInput."},
    {"setFreq", (PyCFunction)ButBR_setFreq, METH_O, "setFreq."},
    {"setQ", (PyCFunction)ButBR_setQ, METH_O, "setQ."},
    {NULL}
};

/* Python heap type slots for ButBR. */
static PyType_Slot ButBRType_slots[] = {
    {Py_tp_doc, "ButBR objects. Second-order Butterworth band-reject filter."},
    {Py_tp_dealloc, ButBR_dealloc},
    {Py_tp_traverse, ButBR_traverse},
    {Py_tp_clear, ButBR_clear},
    {Py_tp_methods, ButBR_methods},
    {Py_tp_members, ButBR_members},
    {Py_tp_getset, ButBR_getset},
    {Py_tp_new, ButBR_new},
    {Py_nb_multiply, ButBR_multiply},
    {Py_nb_add, ButBR_add},
    {Py_nb_subtract, ButBR_sub},
    {Py_nb_true_divide, ButBR_div},
    {Py_nb_inplace_multiply, ButBR_inplace_multiply},
    {Py_nb_inplace_add, ButBR_inplace_add},
    {Py_nb_inplace_subtract, ButBR_inplace_sub},
    {Py_nb_inplace_true_divide, ButBR_inplace_div},
    {0, NULL}
};

/* Python heap type specification for ButBR. */
static PyType_Spec ButBRType_spec = {
    "_pyo.ButBR_base", sizeof(ButBR), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, ButBRType_slots
};

PyTypeObject *PyoCreateButBRType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ButBRType_spec, NULL);
}

/* Python source owners and concrete native ComplexRes state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter freq;
    AsigParameter decay;
    asig_complex_res dsp;
} ComplexRes;

static void ComplexRes_compute(ComplexRes *self)
{
    asig_complex_res_process(&self->dsp);
}

static int ComplexRes_traverse(ComplexRes *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->decay.object);
    Py_VISIT(self->decay.stream);

    return 0;
}

static int ComplexRes_clear(ComplexRes *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_complex_res_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->decay);
    Py_CLEAR(self->server);

    return 0;
}

static void ComplexRes_dealloc(ComplexRes *self)
{
    pyo_GC_UNTRACK(self);
    ComplexRes_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *ComplexRes_getServer(ComplexRes *self)
{
    GET_SERVER
}

static PyObject *ComplexRes_getStream(ComplexRes *self)
{
    GET_STREAM
}

static PyObject *ComplexRes_play(ComplexRes *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *ComplexRes_stop(ComplexRes *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *ComplexRes_setMul(ComplexRes *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *ComplexRes_setAdd(ComplexRes *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *ComplexRes_setDiv(ComplexRes *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *ComplexRes_setSub(ComplexRes *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *ComplexRes_multiply(ComplexRes *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *ComplexRes_add(ComplexRes *self, PyObject *arg)
{
    ADD
}

static PyObject *ComplexRes_sub(ComplexRes *self, PyObject *arg)
{
    SUB
}

static PyObject *ComplexRes_div(ComplexRes *self, PyObject *arg)
{
    DIV
}

static PyObject *ComplexRes_inplace_multiply(ComplexRes *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *ComplexRes_inplace_add(ComplexRes *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *ComplexRes_inplace_sub(ComplexRes *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *ComplexRes_inplace_div(ComplexRes *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *ComplexRes_get_mul(ComplexRes *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int ComplexRes_set_mul(ComplexRes *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = ComplexRes_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *ComplexRes_get_add(ComplexRes *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int ComplexRes_set_add(ComplexRes *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = ComplexRes_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *ComplexRes_out(ComplexRes *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void ComplexRes_apply_freq(void *object, double value, const asig_stream *source)
{
    filter_error(asig_complex_res_set_freq(object, value, source));
}

static PyObject *ComplexRes_setFreq(ComplexRes *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, ComplexRes_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *ComplexRes_get_freq(ComplexRes *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int ComplexRes_set_freq(ComplexRes *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = ComplexRes_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void ComplexRes_apply_decay(void *object, double value, const asig_stream *source)
{
    filter_error(asig_complex_res_set_decay(object, value, source));
}

static PyObject *ComplexRes_setDecay(ComplexRes *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->decay, ComplexRes_apply_decay, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *ComplexRes_get_decay(ComplexRes *self, void *closure)
{
    return Asig_GetParameter(&self->decay, self->dsp.decay);
}

static int ComplexRes_set_decay(ComplexRes *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete decay.");

        return -1;
    }

    PyObject *result = ComplexRes_setDecay(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *ComplexRes_get_input(ComplexRes *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int ComplexRes_set_input(ComplexRes *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_complex_res_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *ComplexRes_setInput(ComplexRes *self, PyObject *arg)
{
    if (ComplexRes_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *ComplexRes_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *freq = NULL;
    PyObject *decay = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq", "decay", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOO",
        keywords,
        &input,
        &freq,
        &decay,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    ComplexRes *self = (ComplexRes *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_complex_res_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(ComplexRes_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (decay)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDecay", decay);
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

/* Native-backed properties and immutable binding identities for ComplexRes. */
static PyGetSetDef ComplexRes_getset[] = {
    {"input", (getter)ComplexRes_get_input, (setter)ComplexRes_set_input, NULL, NULL},
    {"freq", (getter)ComplexRes_get_freq, (setter)ComplexRes_set_freq, NULL, NULL},
    {"decay", (getter)ComplexRes_get_decay, (setter)ComplexRes_set_decay, NULL, NULL},
    {"mul", (getter)ComplexRes_get_mul, (setter)ComplexRes_set_mul, NULL, NULL},
    {"add", (getter)ComplexRes_get_add, (setter)ComplexRes_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for ComplexRes. */
static PyMemberDef ComplexRes_members[] = {
    {"server", T_OBJECT_EX, offsetof(ComplexRes, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(ComplexRes, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for ComplexRes. */
static PyMethodDef ComplexRes_methods[] = {
    {"getServer", (PyCFunction)ComplexRes_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)ComplexRes_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)ComplexRes_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)ComplexRes_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)ComplexRes_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)ComplexRes_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)ComplexRes_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)ComplexRes_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)ComplexRes_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)ComplexRes_setInput, METH_O, "setInput."},
    {"setFreq", (PyCFunction)ComplexRes_setFreq, METH_O, "setFreq."},
    {"setDecay", (PyCFunction)ComplexRes_setDecay, METH_O, "setDecay."},
    {NULL}
};

/* Python heap type slots for ComplexRes. */
static PyType_Slot ComplexResType_slots[] = {
    {Py_tp_doc, "ComplexRes objects. Second order allpass filter."},
    {Py_tp_dealloc, ComplexRes_dealloc},
    {Py_tp_traverse, ComplexRes_traverse},
    {Py_tp_clear, ComplexRes_clear},
    {Py_tp_methods, ComplexRes_methods},
    {Py_tp_members, ComplexRes_members},
    {Py_tp_getset, ComplexRes_getset},
    {Py_tp_new, ComplexRes_new},
    {Py_nb_multiply, ComplexRes_multiply},
    {Py_nb_add, ComplexRes_add},
    {Py_nb_subtract, ComplexRes_sub},
    {Py_nb_true_divide, ComplexRes_div},
    {Py_nb_inplace_multiply, ComplexRes_inplace_multiply},
    {Py_nb_inplace_add, ComplexRes_inplace_add},
    {Py_nb_inplace_subtract, ComplexRes_inplace_sub},
    {Py_nb_inplace_true_divide, ComplexRes_inplace_div},
    {0, NULL}
};

/* Python heap type specification for ComplexRes. */
static PyType_Spec ComplexResType_spec = {
    "_pyo.ComplexRes_base", sizeof(ComplexRes), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, ComplexResType_slots
};

PyTypeObject *PyoCreateComplexResType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ComplexResType_spec, NULL);
}

/* Python source owners and concrete native MoogLP state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter freq;
    AsigParameter res;
    asig_moog_lp dsp;
} MoogLP;

static void MoogLP_compute(MoogLP *self)
{
    asig_moog_lp_process(&self->dsp);
}

static int MoogLP_traverse(MoogLP *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->res.object);
    Py_VISIT(self->res.stream);

    return 0;
}

static int MoogLP_clear(MoogLP *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_moog_lp_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->res);
    Py_CLEAR(self->server);

    return 0;
}

static void MoogLP_dealloc(MoogLP *self)
{
    pyo_GC_UNTRACK(self);
    MoogLP_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *MoogLP_getServer(MoogLP *self)
{
    GET_SERVER
}

static PyObject *MoogLP_getStream(MoogLP *self)
{
    GET_STREAM
}

static PyObject *MoogLP_play(MoogLP *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *MoogLP_stop(MoogLP *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *MoogLP_setMul(MoogLP *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *MoogLP_setAdd(MoogLP *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *MoogLP_setDiv(MoogLP *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *MoogLP_setSub(MoogLP *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *MoogLP_multiply(MoogLP *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *MoogLP_add(MoogLP *self, PyObject *arg)
{
    ADD
}

static PyObject *MoogLP_sub(MoogLP *self, PyObject *arg)
{
    SUB
}

static PyObject *MoogLP_div(MoogLP *self, PyObject *arg)
{
    DIV
}

static PyObject *MoogLP_inplace_multiply(MoogLP *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *MoogLP_inplace_add(MoogLP *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *MoogLP_inplace_sub(MoogLP *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *MoogLP_inplace_div(MoogLP *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *MoogLP_get_mul(MoogLP *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int MoogLP_set_mul(MoogLP *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MoogLP_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *MoogLP_get_add(MoogLP *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int MoogLP_set_add(MoogLP *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MoogLP_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *MoogLP_out(MoogLP *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void MoogLP_apply_freq(void *object, double value, const asig_stream *source)
{
    filter_error(asig_moog_lp_set_freq(object, value, source));
}

static PyObject *MoogLP_setFreq(MoogLP *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, MoogLP_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *MoogLP_get_freq(MoogLP *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int MoogLP_set_freq(MoogLP *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = MoogLP_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void MoogLP_apply_res(void *object, double value, const asig_stream *source)
{
    filter_error(asig_moog_lp_set_res(object, value, source));
}

static PyObject *MoogLP_setRes(MoogLP *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->res, MoogLP_apply_res, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *MoogLP_get_res(MoogLP *self, void *closure)
{
    return Asig_GetParameter(&self->res, self->dsp.res);
}

static int MoogLP_set_res(MoogLP *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete res.");

        return -1;
    }

    PyObject *result = MoogLP_setRes(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MoogLP_get_input(MoogLP *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int MoogLP_set_input(MoogLP *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (filter_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (filter_error(asig_moog_lp_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *MoogLP_setInput(MoogLP *self, PyObject *arg)
{
    if (MoogLP_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MoogLP_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *freq = NULL;
    PyObject *res = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq", "res", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOO",
        keywords,
        &input,
        &freq,
        &res,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    MoogLP *self = (MoogLP *)subtype->tp_alloc(subtype, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (filter_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_moog_lp_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        NULL
    );
    if (filter_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MoogLP_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (res)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setRes", res);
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

/* Native-backed properties and immutable binding identities for MoogLP. */
static PyGetSetDef MoogLP_getset[] = {
    {"input", (getter)MoogLP_get_input, (setter)MoogLP_set_input, NULL, NULL},
    {"freq", (getter)MoogLP_get_freq, (setter)MoogLP_set_freq, NULL, NULL},
    {"res", (getter)MoogLP_get_res, (setter)MoogLP_set_res, NULL, NULL},
    {"mul", (getter)MoogLP_get_mul, (setter)MoogLP_set_mul, NULL, NULL},
    {"add", (getter)MoogLP_get_add, (setter)MoogLP_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for MoogLP. */
static PyMemberDef MoogLP_members[] = {
    {"server", T_OBJECT_EX, offsetof(MoogLP, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(MoogLP, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for MoogLP. */
static PyMethodDef MoogLP_methods[] = {
    {"getServer", (PyCFunction)MoogLP_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)MoogLP_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)MoogLP_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)MoogLP_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)MoogLP_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)MoogLP_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)MoogLP_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)MoogLP_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)MoogLP_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)MoogLP_setInput, METH_O, "setInput."},
    {"setFreq", (PyCFunction)MoogLP_setFreq, METH_O, "setFreq."},
    {"setRes", (PyCFunction)MoogLP_setRes, METH_O, "setRes."},
    {NULL}
};

/* Python heap type slots for MoogLP. */
static PyType_Slot MoogLPType_slots[] = {
    {Py_tp_doc, "MoogLP objects. Second-order resonant bandpass filter."},
    {Py_tp_dealloc, MoogLP_dealloc},
    {Py_tp_traverse, MoogLP_traverse},
    {Py_tp_clear, MoogLP_clear},
    {Py_tp_methods, MoogLP_methods},
    {Py_tp_members, MoogLP_members},
    {Py_tp_getset, MoogLP_getset},
    {Py_tp_new, MoogLP_new},
    {Py_nb_multiply, MoogLP_multiply},
    {Py_nb_add, MoogLP_add},
    {Py_nb_subtract, MoogLP_sub},
    {Py_nb_true_divide, MoogLP_div},
    {Py_nb_inplace_multiply, MoogLP_inplace_multiply},
    {Py_nb_inplace_add, MoogLP_inplace_add},
    {Py_nb_inplace_subtract, MoogLP_inplace_sub},
    {Py_nb_inplace_true_divide, MoogLP_inplace_div},
    {0, NULL}
};

/* Python heap type specification for MoogLP. */
static PyType_Spec MoogLPType_spec = {
    "_pyo.MoogLP_base", sizeof(MoogLP), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, MoogLPType_slots
};

PyTypeObject *PyoCreateMoogLPType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MoogLPType_spec, NULL);
}
