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
#include "tablemodule.h"
#include "interpolation.h"
#include "trig_rand_int.h"
#include "trig_rand.h"
#include "trig_choice.h"
#include "trig_func.h"
#include "trig_linseg.h"
#include "trig_expseg.h"
#include "trig_xnoise.h"
#include "trig_xnoise_midi.h"
#include "counter.h"
#include "thresh.h"
#include "percent.h"
#include "timer.h"
#include "iter.h"
#include "count.h"
#include "next_trig.h"
#include "trig_val.h"

#include <limits.h>
#include <math.h>

/* Convert native status without committing invalid Python references. */
static int trig_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid trigger processor control, list or stream.");
    }

    return -1;
}

/* Snapshot a Python sample list before invoking arbitrary numeric conversions. */
static MYFLT * trig_samples(PyObject *arg, Py_ssize_t *count)
{
    if (!PyList_Check(arg) || PyList_GET_SIZE(arg) < 1)
    {
        PyErr_SetString(PyExc_ValueError, "Expected a nonempty list.");
        return NULL;
    }

    *count = PyList_GET_SIZE(arg);
    if (*count > INT_MAX || (size_t)*count > SIZE_MAX / sizeof(MYFLT))
    {
        PyErr_SetString(PyExc_ValueError, "Too many choices.");
        return NULL;
    }

    PyObject *snapshot = PyList_GetSlice(arg, 0, *count);
    MYFLT *values = PyMem_Malloc((size_t)*count * sizeof(*values));
    if (!snapshot || !values)
    {
        Py_XDECREF(snapshot);
        PyMem_Free(values);
        PyErr_NoMemory();
        return NULL;
    }

    for (Py_ssize_t i = 0; i < *count; i++)
    {
        values[i] = PyFloat_AsDouble(PyList_GET_ITEM(snapshot, i));
        if (PyErr_Occurred())
        {
            Py_DECREF(snapshot);
            PyMem_Free(values);
            return NULL;
        }
    }

    Py_DECREF(snapshot);

    return values;
}

/* Convert pending point times and targets completely before replacing native storage. */
static MYFLT * trig_points(PyObject *arg, Py_ssize_t *count)
{
    if (!PyList_Check(arg) || PyList_GET_SIZE(arg) < 2)
    {
        PyErr_SetString(PyExc_ValueError, "Expected at least two envelope points.");
        return NULL;
    }

    *count = PyList_GET_SIZE(arg);
    if (*count > INT_MAX || (size_t)*count > SIZE_MAX / (2 * sizeof(MYFLT)))
    {
        PyErr_SetString(PyExc_ValueError, "Too many envelope points.");
        return NULL;
    }

    PyObject *snapshot = PyList_GetSlice(arg, 0, *count);
    MYFLT *values = PyMem_Malloc((size_t)*count * 2 * sizeof(*values));
    if (!snapshot || !values)
    {
        Py_XDECREF(snapshot);
        PyMem_Free(values);
        PyErr_NoMemory();
        return NULL;
    }

    for (Py_ssize_t i = 0; i < *count; i++)
    {
        PyObject *point = PyList_GET_ITEM(snapshot, i);
        if (!PyTuple_Check(point) || PyTuple_GET_SIZE(point) != 2)
        {
            PyErr_SetString(PyExc_TypeError, "Envelope points must be (seconds, value) tuples.");
            Py_DECREF(snapshot);
            PyMem_Free(values);
            return NULL;
        }

        values[i] = PyFloat_AsDouble(PyTuple_GET_ITEM(point, 0));
        values[*count + i] = PyFloat_AsDouble(PyTuple_GET_ITEM(point, 1));
        if (PyErr_Occurred())
        {
            Py_DECREF(snapshot);
            PyMem_Free(values);
            return NULL;
        }
    }

    Py_DECREF(snapshot);

    return values;
}

/* Python providers and callbacks around concrete native TrigRandInt state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter max;
    asig_trig_rand_int dsp;
} TrigRandInt;

static void TrigRandInt_compute(TrigRandInt *self)
{
    asig_trig_rand_int_process(&self->dsp);
}

static int TrigRandInt_traverse(TrigRandInt *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->max.object);
    Py_VISIT(self->max.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int TrigRandInt_clear(TrigRandInt *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_trig_rand_int_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->max);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void TrigRandInt_dealloc(TrigRandInt *self)
{
    pyo_GC_UNTRACK(self);
    TrigRandInt_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * TrigRandInt_getServer(TrigRandInt *self)
{
    GET_SERVER
}

static PyObject * TrigRandInt_getStream(TrigRandInt *self)
{
    GET_STREAM
}

static PyObject * TrigRandInt_play(TrigRandInt *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * TrigRandInt_stop(TrigRandInt *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * TrigRandInt_out(TrigRandInt *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * TrigRandInt_setMul(TrigRandInt *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * TrigRandInt_setAdd(TrigRandInt *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * TrigRandInt_setSub(TrigRandInt *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * TrigRandInt_setDiv(TrigRandInt *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * TrigRandInt_multiply(TrigRandInt *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * TrigRandInt_add(TrigRandInt *self, PyObject *arg)
{
    ADD
}

static PyObject * TrigRandInt_sub(TrigRandInt *self, PyObject *arg)
{
    SUB
}

static PyObject * TrigRandInt_div(TrigRandInt *self, PyObject *arg)
{
    DIV
}

static PyObject * TrigRandInt_inplace_multiply(TrigRandInt *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * TrigRandInt_inplace_add(TrigRandInt *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * TrigRandInt_inplace_sub(TrigRandInt *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * TrigRandInt_inplace_div(TrigRandInt *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * TrigRandInt_get_mul(TrigRandInt *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int TrigRandInt_set_mul(TrigRandInt *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigRandInt_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TrigRandInt_get_add(TrigRandInt *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int TrigRandInt_set_add(TrigRandInt *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigRandInt_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void TrigRandInt_apply_input(void *object, double value, const asig_stream *source)
{
    trig_error(asig_trig_rand_int_set_input(object, value, source));
}

static PyObject * TrigRandInt_setInput(TrigRandInt *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, TrigRandInt_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * TrigRandInt_get_input(TrigRandInt *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int TrigRandInt_set_input(TrigRandInt *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = TrigRandInt_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void TrigRandInt_apply_max(void *object, double value, const asig_stream *source)
{
    trig_error(asig_trig_rand_int_set_max(object, value, source));
}

static PyObject * TrigRandInt_setMax(TrigRandInt *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->max, TrigRandInt_apply_max, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * TrigRandInt_get_max(TrigRandInt *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->max, self->dsp.max);
}

static int TrigRandInt_set_max(TrigRandInt *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = TrigRandInt_setMax(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TrigRandInt_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_max = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    static char *keywords[] = {"input", "max", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OOO", keywords, &arg_input, &arg_max, &arg_mul, &arg_add))
    {
        return NULL;
    }

    TrigRandInt *self = (TrigRandInt *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (trig_error(
        asig_trig_rand_int_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            asig_server_get_buffer_size( server ),
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = TrigRandInt_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_max)
    {
        PyObject *result = TrigRandInt_setMax(self, arg_max);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = TrigRandInt_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = TrigRandInt_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        Py_DECREF(self);
        return NULL;
    }

    Server_generateSeed((Server *)self->server, TRIGRANDINT_ID);
    asig_trig_rand_int_set_random_state(&self->dsp, &state->rand_seed);
    asig_trig_rand_int_reset_random(&self->dsp);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TrigRandInt_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed control properties. */
/* Python type metadata for TrigRandInt_getset. */
static PyGetSetDef TrigRandInt_getset[] =
{
    {"input", (getter)TrigRandInt_get_input, (setter)TrigRandInt_set_input, NULL, NULL},
    {"max", (getter)TrigRandInt_get_max, (setter)TrigRandInt_set_max, NULL, NULL},
    {"mul", (getter)TrigRandInt_get_mul, (setter)TrigRandInt_set_mul, NULL, NULL},
    {"add", (getter)TrigRandInt_get_add, (setter)TrigRandInt_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for TrigRandInt_members. */
static PyMemberDef TrigRandInt_members[] =
{
    {"server", T_OBJECT_EX, offsetof(TrigRandInt, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(TrigRandInt, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrigRandInt_methods. */
static PyMethodDef TrigRandInt_methods[] =
{
    {"getServer", (PyCFunction)TrigRandInt_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TrigRandInt_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)TrigRandInt_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)TrigRandInt_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)TrigRandInt_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMax", (PyCFunction)TrigRandInt_setMax, METH_O, "Sets maximum possible value."},
    {"setMul", (PyCFunction)TrigRandInt_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)TrigRandInt_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)TrigRandInt_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)TrigRandInt_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrigRandIntType_slots. */
static PyType_Slot TrigRandIntType_slots[] =
{
    {Py_tp_dealloc, TrigRandInt_dealloc},
    {Py_tp_doc, "TrigRandInt objects. Generates a new random integer value on a trigger signal."},
    {Py_tp_traverse, TrigRandInt_traverse},
    {Py_tp_clear, TrigRandInt_clear},
    {Py_tp_methods, TrigRandInt_methods},
    {Py_tp_members, TrigRandInt_members},
    {Py_nb_add, TrigRandInt_add},
    {Py_nb_subtract, TrigRandInt_sub},
    {Py_nb_multiply, TrigRandInt_multiply},
    {Py_nb_true_divide, TrigRandInt_div},
    {Py_nb_inplace_add, TrigRandInt_inplace_add},
    {Py_nb_inplace_subtract, TrigRandInt_inplace_sub},
    {Py_nb_inplace_multiply, TrigRandInt_inplace_multiply},
    {Py_nb_inplace_true_divide, TrigRandInt_inplace_div},
    {Py_tp_getset, TrigRandInt_getset},
    {Py_tp_new, TrigRandInt_new},
    {0, NULL}
};

/* Python type metadata for TrigRandIntType_spec. */
static PyType_Spec TrigRandIntType_spec =
{
    "_pyo.TrigRandInt_base",
    sizeof(TrigRandInt),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TrigRandIntType_slots
};

PyTypeObject * PyoCreateTrigRandIntType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TrigRandIntType_spec, NULL);
}

/* Python providers and callbacks around concrete native TrigRand state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter min;
    AsigParameter max;
    asig_trig_rand dsp;
} TrigRand;

static void TrigRand_compute(TrigRand *self)
{
    asig_trig_rand_process(&self->dsp);
}

static int TrigRand_traverse(TrigRand *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->min.object);
    Py_VISIT(self->min.stream);
    Py_VISIT(self->max.object);
    Py_VISIT(self->max.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int TrigRand_clear(TrigRand *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_trig_rand_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->min);
    Asig_ClearParameter(&self->max);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void TrigRand_dealloc(TrigRand *self)
{
    pyo_GC_UNTRACK(self);
    TrigRand_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * TrigRand_getServer(TrigRand *self)
{
    GET_SERVER
}

static PyObject * TrigRand_getStream(TrigRand *self)
{
    GET_STREAM
}

static PyObject * TrigRand_play(TrigRand *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * TrigRand_stop(TrigRand *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * TrigRand_out(TrigRand *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * TrigRand_setMul(TrigRand *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * TrigRand_setAdd(TrigRand *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * TrigRand_setSub(TrigRand *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * TrigRand_setDiv(TrigRand *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * TrigRand_multiply(TrigRand *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * TrigRand_add(TrigRand *self, PyObject *arg)
{
    ADD
}

static PyObject * TrigRand_sub(TrigRand *self, PyObject *arg)
{
    SUB
}

static PyObject * TrigRand_div(TrigRand *self, PyObject *arg)
{
    DIV
}

static PyObject * TrigRand_inplace_multiply(TrigRand *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * TrigRand_inplace_add(TrigRand *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * TrigRand_inplace_sub(TrigRand *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * TrigRand_inplace_div(TrigRand *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * TrigRand_get_mul(TrigRand *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int TrigRand_set_mul(TrigRand *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigRand_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TrigRand_get_add(TrigRand *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int TrigRand_set_add(TrigRand *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigRand_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void TrigRand_apply_input(void *object, double value, const asig_stream *source)
{
    trig_error(asig_trig_rand_set_input(object, value, source));
}

static PyObject * TrigRand_setInput(TrigRand *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, TrigRand_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * TrigRand_get_input(TrigRand *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int TrigRand_set_input(TrigRand *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = TrigRand_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void TrigRand_apply_min(void *object, double value, const asig_stream *source)
{
    trig_error(asig_trig_rand_set_min(object, value, source));
}

static PyObject * TrigRand_setMin(TrigRand *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->min, TrigRand_apply_min, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * TrigRand_get_min(TrigRand *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->min, self->dsp.min);
}

static int TrigRand_set_min(TrigRand *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = TrigRand_setMin(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void TrigRand_apply_max(void *object, double value, const asig_stream *source)
{
    trig_error(asig_trig_rand_set_max(object, value, source));
}

static PyObject * TrigRand_setMax(TrigRand *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->max, TrigRand_apply_max, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * TrigRand_get_max(TrigRand *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->max, self->dsp.max);
}

static int TrigRand_set_max(TrigRand *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = TrigRand_setMax(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TrigRand_setPort(TrigRand *self, PyObject *arg)
{
    MYFLT seconds = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || trig_error(asig_trig_rand_set_port(&self->dsp, seconds)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject * TrigRand_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_min = NULL;
    PyObject *arg_max = NULL;
    PyObject *arg_port = NULL;
    PyObject *arg_init = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    static char *keywords[] = {"input", "min", "max", "port", "init", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOOOO",
        keywords,
        &arg_input,
        &arg_min,
        &arg_max,
        &arg_port,
        &arg_init,
        &arg_mul,
        &arg_add
    ))
    {
        return NULL;
    }

    TrigRand *self = (TrigRand *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (trig_error(
        asig_trig_rand_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            asig_server_get_buffer_size( server ),
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = TrigRand_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_min)
    {
        PyObject *result = TrigRand_setMin(self, arg_min);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_max)
    {
        PyObject *result = TrigRand_setMax(self, arg_max);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_port)
    {
        PyObject *result = TrigRand_setPort(self, arg_port);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_init)
    {
        MYFLT value = PyFloat_AsDouble(arg_init);
        if (PyErr_Occurred())
        {
            Py_DECREF(self);
            return NULL;
        }

        self->dsp.value = value;
        self->dsp.current_value = value;
    }

    if (arg_mul)
    {
        PyObject *result = TrigRand_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = TrigRand_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        Py_DECREF(self);
        return NULL;
    }

    Server_generateSeed((Server *)self->server, TRIGRAND_ID);
    asig_trig_rand_set_random_state(&self->dsp, &state->rand_seed);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TrigRand_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed control properties. */
/* Python type metadata for TrigRand_getset. */
static PyGetSetDef TrigRand_getset[] =
{
    {"input", (getter)TrigRand_get_input, (setter)TrigRand_set_input, NULL, NULL},
    {"min", (getter)TrigRand_get_min, (setter)TrigRand_set_min, NULL, NULL},
    {"max", (getter)TrigRand_get_max, (setter)TrigRand_set_max, NULL, NULL},
    {"mul", (getter)TrigRand_get_mul, (setter)TrigRand_set_mul, NULL, NULL},
    {"add", (getter)TrigRand_get_add, (setter)TrigRand_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for TrigRand_members. */
static PyMemberDef TrigRand_members[] =
{
    {"server", T_OBJECT_EX, offsetof(TrigRand, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(TrigRand, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrigRand_methods. */
static PyMethodDef TrigRand_methods[] =
{
    {"getServer", (PyCFunction)TrigRand_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TrigRand_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)TrigRand_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)TrigRand_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)TrigRand_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMin", (PyCFunction)TrigRand_setMin, METH_O, "Sets minimum possible value."},
    {"setMax", (PyCFunction)TrigRand_setMax, METH_O, "Sets maximum possible value."},
    {"setPort", (PyCFunction)TrigRand_setPort, METH_O, "Sets a new ramp time value."},
    {"setMul", (PyCFunction)TrigRand_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)TrigRand_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)TrigRand_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)TrigRand_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrigRandType_slots. */
static PyType_Slot TrigRandType_slots[] =
{
    {Py_tp_dealloc, TrigRand_dealloc},
    {Py_tp_doc, "TrigRand objects. Generates a new random value on a trigger signal."},
    {Py_tp_traverse, TrigRand_traverse},
    {Py_tp_clear, TrigRand_clear},
    {Py_tp_methods, TrigRand_methods},
    {Py_tp_members, TrigRand_members},
    {Py_nb_add, TrigRand_add},
    {Py_nb_subtract, TrigRand_sub},
    {Py_nb_multiply, TrigRand_multiply},
    {Py_nb_true_divide, TrigRand_div},
    {Py_nb_inplace_add, TrigRand_inplace_add},
    {Py_nb_inplace_subtract, TrigRand_inplace_sub},
    {Py_nb_inplace_multiply, TrigRand_inplace_multiply},
    {Py_nb_inplace_true_divide, TrigRand_inplace_div},
    {Py_tp_getset, TrigRand_getset},
    {Py_tp_new, TrigRand_new},
    {0, NULL}
};

/* Python type metadata for TrigRandType_spec. */
static PyType_Spec TrigRandType_spec =
{
    "_pyo.TrigRand_base",
    sizeof(TrigRand),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TrigRandType_slots
};

PyTypeObject * PyoCreateTrigRandType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TrigRandType_spec, NULL);
}

/*********************************************************************************************/
/* TrigChoice ********************************************************************************/
/*********************************************************************************************/
/* Python providers and callbacks around concrete native TrigChoice state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    asig_trig_choice dsp;
} TrigChoice;

static void TrigChoice_compute(TrigChoice *self)
{
    asig_trig_choice_process(&self->dsp);
}

static int TrigChoice_traverse(TrigChoice *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int TrigChoice_clear(TrigChoice *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_trig_choice_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void TrigChoice_dealloc(TrigChoice *self)
{
    pyo_GC_UNTRACK(self);
    TrigChoice_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * TrigChoice_getServer(TrigChoice *self)
{
    GET_SERVER
}

static PyObject * TrigChoice_getStream(TrigChoice *self)
{
    GET_STREAM
}

static PyObject * TrigChoice_play(TrigChoice *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * TrigChoice_stop(TrigChoice *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * TrigChoice_out(TrigChoice *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * TrigChoice_setMul(TrigChoice *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * TrigChoice_setAdd(TrigChoice *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * TrigChoice_setSub(TrigChoice *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * TrigChoice_setDiv(TrigChoice *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * TrigChoice_multiply(TrigChoice *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * TrigChoice_add(TrigChoice *self, PyObject *arg)
{
    ADD
}

static PyObject * TrigChoice_sub(TrigChoice *self, PyObject *arg)
{
    SUB
}

static PyObject * TrigChoice_div(TrigChoice *self, PyObject *arg)
{
    DIV
}

static PyObject * TrigChoice_inplace_multiply(TrigChoice *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * TrigChoice_inplace_add(TrigChoice *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * TrigChoice_inplace_sub(TrigChoice *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * TrigChoice_inplace_div(TrigChoice *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * TrigChoice_get_mul(TrigChoice *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int TrigChoice_set_mul(TrigChoice *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigChoice_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TrigChoice_get_add(TrigChoice *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int TrigChoice_set_add(TrigChoice *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigChoice_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void TrigChoice_apply_input(void *object, double value, const asig_stream *source)
{
    trig_error(asig_trig_choice_set_input(object, value, source));
}

static PyObject * TrigChoice_setInput(TrigChoice *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, TrigChoice_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * TrigChoice_get_input(TrigChoice *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int TrigChoice_set_input(TrigChoice *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = TrigChoice_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TrigChoice_setChoice(TrigChoice *self, PyObject *arg)
{
    Py_ssize_t count;
    MYFLT *values = trig_samples(arg, &count);
    if (!values)
    {
        return NULL;
    }

    asig_status status = asig_trig_choice_set_choice(&self->dsp, values, (size_t)count);
    PyMem_Free(values);
    if (trig_error(status) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject * TrigChoice_setPort(TrigChoice *self, PyObject *arg)
{
    MYFLT seconds = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || trig_error(asig_trig_choice_set_port(&self->dsp, seconds)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject * TrigChoice_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_choice = NULL;
    PyObject *arg_port = NULL;
    PyObject *arg_init = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    static char *keywords[] = {"input", "choice", "port", "init", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO|OOOO",
        keywords,
        &arg_input,
        &arg_choice,
        &arg_port,
        &arg_init,
        &arg_mul,
        &arg_add
    ))
    {
        return NULL;
    }

    TrigChoice *self = (TrigChoice *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (trig_error(
        asig_trig_choice_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            asig_server_get_buffer_size( server ),
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = TrigChoice_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_choice)
    {
        PyObject *result = TrigChoice_setChoice(self, arg_choice);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_port)
    {
        PyObject *result = TrigChoice_setPort(self, arg_port);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_init)
    {
        MYFLT value = PyFloat_AsDouble(arg_init);
        if (PyErr_Occurred())
        {
            Py_DECREF(self);
            return NULL;
        }

        self->dsp.value = value;
        self->dsp.current_value = value;
    }

    if (arg_mul)
    {
        PyObject *result = TrigChoice_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = TrigChoice_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        Py_DECREF(self);
        return NULL;
    }

    Server_generateSeed((Server *)self->server, TRIGCHOICE_ID);
    asig_trig_choice_set_random_state(&self->dsp, &state->rand_seed);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TrigChoice_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed control properties. */
/* Python type metadata for TrigChoice_getset. */
static PyGetSetDef TrigChoice_getset[] =
{
    {"input", (getter)TrigChoice_get_input, (setter)TrigChoice_set_input, NULL, NULL},
    {"mul", (getter)TrigChoice_get_mul, (setter)TrigChoice_set_mul, NULL, NULL},
    {"add", (getter)TrigChoice_get_add, (setter)TrigChoice_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for TrigChoice_members. */
static PyMemberDef TrigChoice_members[] =
{
    {"server", T_OBJECT_EX, offsetof(TrigChoice, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(TrigChoice, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrigChoice_methods. */
static PyMethodDef TrigChoice_methods[] =
{
    {"getServer", (PyCFunction)TrigChoice_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TrigChoice_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)TrigChoice_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)TrigChoice_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)TrigChoice_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setChoice", (PyCFunction)TrigChoice_setChoice, METH_O, "Sets possible values."},
    {"setPort", (PyCFunction)TrigChoice_setPort, METH_O, "Sets new portamento time."},
    {"setMul", (PyCFunction)TrigChoice_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)TrigChoice_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)TrigChoice_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)TrigChoice_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrigChoiceType_slots. */
static PyType_Slot TrigChoiceType_slots[] =
{
    {Py_tp_dealloc, TrigChoice_dealloc},
    {Py_tp_doc, "TrigChoice objects. Generates a new random value pick in a user choice on a trigger signal."},
    {Py_tp_traverse, TrigChoice_traverse},
    {Py_tp_clear, TrigChoice_clear},
    {Py_tp_methods, TrigChoice_methods},
    {Py_tp_members, TrigChoice_members},
    {Py_nb_add, TrigChoice_add},
    {Py_nb_subtract, TrigChoice_sub},
    {Py_nb_multiply, TrigChoice_multiply},
    {Py_nb_true_divide, TrigChoice_div},
    {Py_nb_inplace_add, TrigChoice_inplace_add},
    {Py_nb_inplace_subtract, TrigChoice_inplace_sub},
    {Py_nb_inplace_multiply, TrigChoice_inplace_multiply},
    {Py_nb_inplace_true_divide, TrigChoice_inplace_div},
    {Py_tp_getset, TrigChoice_getset},
    {Py_tp_new, TrigChoice_new},
    {0, NULL}
};

/* Python type metadata for TrigChoiceType_spec. */
static PyType_Spec TrigChoiceType_spec =
{
    "_pyo.TrigChoice_base",
    sizeof(TrigChoice),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TrigChoiceType_slots
};

PyTypeObject * PyoCreateTrigChoiceType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TrigChoiceType_spec, NULL);
}

/*********************************************************************************************/
/* TrigFunc ********************************************************************************/
/*********************************************************************************************/
/* Python providers and callbacks around concrete native TrigFunc state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    PyObject *func;
    PyObject *arg;
    asig_trig_func dsp;
} TrigFunc;

static void TrigFunc_compute(TrigFunc *self)
{
    PyObject *provider = Py_XNewRef(self->input.object);
    PyObject *stream = Py_XNewRef(self->input.stream);
    asig_trig_func_process(&self->dsp);
    Py_XDECREF(stream);
    Py_XDECREF(provider);
}

static int TrigFunc_traverse(TrigFunc *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->func);
    Py_VISIT(self->arg);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int TrigFunc_clear(TrigFunc *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_trig_func_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->func);
    Py_CLEAR(self->arg);
    Py_CLEAR(self->server);

    return 0;
}

static void TrigFunc_dealloc(TrigFunc *self)
{
    pyo_GC_UNTRACK(self);
    TrigFunc_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * TrigFunc_getServer(TrigFunc *self)
{
    GET_SERVER
}

static PyObject * TrigFunc_getStream(TrigFunc *self)
{
    GET_STREAM
}

static PyObject * TrigFunc_play(TrigFunc *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * TrigFunc_stop(TrigFunc *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static void TrigFunc_apply_input(void *object, double value, const asig_stream *source)
{
    trig_error(asig_trig_func_set_input(object, value, source));
}

static PyObject * TrigFunc_setInput(TrigFunc *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, TrigFunc_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * TrigFunc_get_input(TrigFunc *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int TrigFunc_set_input(TrigFunc *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = TrigFunc_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Snapshot callable/argument references across arbitrary callback reentry. */
static int TrigFunc_dispatch(void *object)
{
    TrigFunc *self = object;
    PyObject *function = Py_NewRef(self->func);
    PyObject *argument = Py_NewRef(self->arg);
    PyObject *result = argument == Py_None ? PyObject_CallNoArgs(function) : PyObject_CallOneArg(function, argument);
    Py_DECREF(argument);
    Py_DECREF(function);
    if (!result)
    {
        PyErr_Print();
        return 0;
    }

    Py_DECREF(result);

    return 1;
}

static PyObject * TrigFunc_setFunction(TrigFunc *self, PyObject *arg)
{
    if (!PyCallable_Check(arg))
    {
        PyErr_SetString(PyExc_TypeError, "Trigger function must be callable.");
        return NULL;
    }

    Py_INCREF(arg);
    Py_XSETREF(self->func, arg);
    Py_RETURN_NONE;
}

static PyObject * TrigFunc_setArg(TrigFunc *self, PyObject *arg)
{
    Py_INCREF(arg);
    Py_XSETREF(self->arg, arg);
    Py_RETURN_NONE;
}

static PyObject * TrigFunc_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_function = NULL;
    PyObject *arg_arg = NULL;
    static char *keywords[] = {"input", "function", "arg", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OO|O", keywords, &arg_input, &arg_function, &arg_arg))
    {
        return NULL;
    }

    TrigFunc *self = (TrigFunc *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (trig_error(
        asig_trig_func_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            asig_server_get_buffer_size( server ),
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->arg = Py_NewRef(Py_None);
    if (arg_input)
    {
        PyObject *result = TrigFunc_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_function)
    {
        PyObject *result = TrigFunc_setFunction(self, arg_function);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_arg)
    {
        PyObject *result = TrigFunc_setArg(self, arg_arg);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    asig_trig_func_set_callback(&self->dsp, TrigFunc_dispatch, self);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TrigFunc_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed control properties. */
/* Python type metadata for TrigFunc_getset. */
static PyGetSetDef TrigFunc_getset[] =
{
    {"input", (getter)TrigFunc_get_input, (setter)TrigFunc_set_input, NULL, NULL},
    {NULL}
};

/* Python type metadata for TrigFunc_members. */
static PyMemberDef TrigFunc_members[] =
{
    {"server", T_OBJECT_EX, offsetof(TrigFunc, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(TrigFunc, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrigFunc_methods. */
static PyMethodDef TrigFunc_methods[] =
{
    {"getServer", (PyCFunction)TrigFunc_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TrigFunc_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)TrigFunc_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)TrigFunc_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setFunction", (PyCFunction)TrigFunc_setFunction, METH_O, "Sets function to be called."},
    {"setArg", (PyCFunction)TrigFunc_setArg, METH_O, "Sets function's argument."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrigFuncType_slots. */
static PyType_Slot TrigFuncType_slots[] =
{
    {Py_tp_dealloc, TrigFunc_dealloc},
    {Py_tp_doc, "TrigFunc objects. Called a function on a trigger signal."},
    {Py_tp_traverse, TrigFunc_traverse},
    {Py_tp_clear, TrigFunc_clear},
    {Py_tp_methods, TrigFunc_methods},
    {Py_tp_members, TrigFunc_members},
    {Py_tp_getset, TrigFunc_getset},
    {Py_tp_new, TrigFunc_new},
    {0, NULL}
};

/* Python type metadata for TrigFuncType_spec. */
static PyType_Spec TrigFuncType_spec =
{
    "_pyo.TrigFunc_base",
    sizeof(TrigFunc),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TrigFuncType_slots
};

PyTypeObject * PyoCreateTrigFuncType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TrigFuncType_spec, NULL);
}

/*********************************************************************************************/
/* TrigEnv *********************************************************************************/
/*********************************************************************************************/
/* Translate native construction errors at the Python boundary. */
static int trigger_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid trigger configuration or connection.");
    }

    return -1;
}

/* Python references and concrete native TrigEnv state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter dur;
    TableStream *table;
    asig_trig_env dsp;
} TrigEnv;

static void TrigEnv_compute_next_data_frame(TrigEnv *self)
{
    asig_trig_env_process(&self->dsp);
}

static int TrigEnv_traverse(TrigEnv *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->dur.object);
    Py_VISIT(self->dur.stream);
    Py_VISIT(self->table);
    return 0;
}

static int TrigEnv_clear(TrigEnv *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_trig_env_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input.object);
    Py_CLEAR(self->input.stream);
    Py_CLEAR(self->dur.object);
    Py_CLEAR(self->dur.stream);
    Py_CLEAR(self->table);
    Py_CLEAR(self->server);
    return 0;
}

static void TrigEnv_dealloc(TrigEnv *self)
{
    pyo_GC_UNTRACK(self);
    TrigEnv_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *TrigEnv_getServer(TrigEnv *self)
{
    Py_INCREF(self->server);
    return self->server;
}

static PyObject *TrigEnv_getStream(TrigEnv *self)
{
    Py_INCREF(self->stream);
    return (PyObject *)self->stream;
}

static PyObject *TrigEnv_play(TrigEnv *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *TrigEnv_stop(TrigEnv *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Stop(&self->dsp.base, args, kwds);
    if (result && !self->dsp.base.stream.active)
    {
        asig_trig_env_stop(&self->dsp);
    }

    return result;
}

static PyObject *TrigEnv_setMul(TrigEnv *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *TrigEnv_setAdd(TrigEnv *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *TrigEnv_setSub(TrigEnv *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *TrigEnv_setDiv(TrigEnv *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *TrigEnv_multiply(TrigEnv *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *TrigEnv_add(TrigEnv *self, PyObject *arg)
{
    ADD
}

static PyObject *TrigEnv_sub(TrigEnv *self, PyObject *arg)
{
    SUB
}

static PyObject *TrigEnv_div(TrigEnv *self, PyObject *arg)
{
    DIV
}

static PyObject *TrigEnv_inplace_multiply(TrigEnv *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *TrigEnv_inplace_add(TrigEnv *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *TrigEnv_inplace_sub(TrigEnv *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *TrigEnv_inplace_div(TrigEnv *self, PyObject *arg)
{
    INPLACE_DIV
}

/* Validated bindings commit source references after native connection updates. */
static void TrigEnv_apply_dur(void *object, double value, const asig_stream *source)
{
    asig_trig_env *self = object;
    if (source)
    {
        asig_trig_env_set_dur_stream(self, source);
    }
    else
    {
        asig_trig_env_set_dur(self, value);
    }
}

static PyObject *TrigEnv_setDur(TrigEnv *self, PyObject *arg)
{
    if (arg && PyNumber_Check(arg))
    {
        double value = PyFloat_AsDouble(arg);
        if (PyErr_Occurred())
        {
            return NULL;
        }

        if (!isfinite(value))
        {
            PyErr_SetString(PyExc_ValueError, "Invalid dur in seconds.");
            return NULL;
        }
    }

    return Asig_SetParameter(arg, &self->dur, TrigEnv_apply_dur, &self->dsp, self->dsp.base.bufsize);
}

/* Each view owns its producer; the producer does not retain views or form a cycle. */
static PyObject *TrigEnv_getTriggerStream(TrigEnv *self)
{
    TriggerStream *stream;
    MAKE_NEW_TRIGGER_STREAM(stream, PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM), NULL);
    if (!stream)
    {
        return NULL;
    }

    TriggerStream_setData(stream, self->dsp.triggers);
    Py_INCREF(self);
    stream->owner = (PyObject *)self;
    return (PyObject *)stream;
}

static PyObject *TrigEnv_get_trigger_stream(TrigEnv *self, void *closure)
{
    (void)closure;
    return TrigEnv_getTriggerStream(self);
}

static PyObject *TrigEnv_getTable(TrigEnv *self)
{
    Py_INCREF(self->table);
    return (PyObject *)self->table;
}

static PyObject *TrigEnv_setTable(TrigEnv *self, PyObject *arg)
{
    TableStream *table = Asig_GetTable(arg);
    if (!table)
    {
        return NULL;
    }

    if (trigger_error(asig_trig_env_set_table(&self->dsp, table->core)) < 0)
    {
        Py_DECREF(table);
        return NULL;
    }

    Py_XSETREF(self->table, table);
    Py_RETURN_NONE;
}

static PyObject *TrigEnv_setInterp(TrigEnv *self, PyObject *arg)
{
    long mode = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (mode < 0 || mode > 4)
    {
        PyErr_SetString(PyExc_ValueError, "Interpolation mode must be between zero and four.");
        return NULL;
    }

    asig_trig_env_set_interp(&self->dsp, (int)mode);
    Py_RETURN_NONE;
}

static PyObject *TrigEnv_out(TrigEnv *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *TrigEnv_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *table, *dur = NULL, *mul = NULL, *add = NULL;
    int interp = 2;
    static char *keywords[] = {"input", "table", "dur", "interp", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OO|OiOO", keywords,
            &input, &table, &dur, &interp, &mul, &add))
    {
        return NULL;
    }

    TrigEnv *self = (TrigEnv *)type->tp_alloc(type, 0);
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

    self->table = Asig_GetTable(table);
    if (!self->table)
    {
        Py_DECREF(self);
        return NULL;
    }

    Py_INCREF(input);
    self->input.object = input;
    asig_status status = asig_trig_env_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        self->table->core,
        NULL
    );
    if (trigger_error(status) < 0 || trigger_error(asig_trig_env_set_interp(&self->dsp, interp)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_bindCore(self->stream, &self->dsp.base.stream);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TrigEnv_compute_next_data_frame));
    PyObject *values[] = {dur, mul, add};
    PyObject *(*setters[])(TrigEnv *, PyObject *) = {TrigEnv_setDur, TrigEnv_setMul, TrigEnv_setAdd};
    for (int i = 0; i < 3; i++)
    {
        if (values[i])
        {
            PyObject *result = setters[i](self, values[i]);
            if (!result)
            {
                Py_DECREF(self);
                return NULL;
            }

            Py_DECREF(result);
        }
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    asig_trig_env_play(&self->dsp);
    return (PyObject *)self;
}

static PyObject *TrigEnv_get_dur(TrigEnv *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->dur, self->dsp.dur);
}

static int TrigEnv_set_dur(TrigEnv *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger parameters.");
        return -1;
    }

    PyObject *result = TrigEnv_setDur(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *TrigEnv_get_mul(TrigEnv *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int TrigEnv_set_mul(TrigEnv *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger parameters.");
        return -1;
    }

    PyObject *result = TrigEnv_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *TrigEnv_get_add(TrigEnv *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int TrigEnv_set_add(TrigEnv *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger parameters.");
        return -1;
    }

    PyObject *result = TrigEnv_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

/* Native-backed parameter descriptors. */
static PyGetSetDef TrigEnv_getset[] =
{
    {"trig_stream", (getter)TrigEnv_get_trigger_stream, NULL, "Owner-backed completion view.", NULL},
    {"dur", (getter)TrigEnv_get_dur, (setter)TrigEnv_set_dur, "dur parameter.", NULL},
    {"mul", (getter)TrigEnv_get_mul, (setter)TrigEnv_set_mul, "mul parameter.", NULL},
    {"add", (getter)TrigEnv_get_add, (setter)TrigEnv_set_add, "add parameter.", NULL},
    {NULL}
};

/* Python lifetime references exposed for compatibility. */
static PyMemberDef TrigEnv_members[] =
{
    {"server", T_OBJECT_EX, offsetof(TrigEnv, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(TrigEnv, stream), READONLY, "Scheduling stream."},
    {"table", T_OBJECT_EX, offsetof(TrigEnv, table), READONLY, "Table stream."},
    {NULL}
};

/* Python methods for the concrete trigger adapter. */
static PyMethodDef TrigEnv_methods[] =
{
    {"getTable", (PyCFunction)TrigEnv_getTable, METH_NOARGS, "Returns waveform table object."},
    {"getServer", (PyCFunction)TrigEnv_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TrigEnv_getStream, METH_NOARGS, "Returns stream object."},
    {"_getTriggerStream", (PyCFunction)TrigEnv_getTriggerStream, METH_NOARGS, "Returns trigger stream object."},
    {"play", (PyCFunction)TrigEnv_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)TrigEnv_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)TrigEnv_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setTable", (PyCFunction)TrigEnv_setTable, METH_O, "Sets envelope table."},
    {"setDur", (PyCFunction)TrigEnv_setDur, METH_O, "Sets envelope duration in second."},
    {"setInterp", (PyCFunction)TrigEnv_setInterp, METH_O, "Sets oscillator interpolation mode."},
    {"setMul", (PyCFunction)TrigEnv_setMul, METH_O, "Sets mul factor."},
    {"setAdd", (PyCFunction)TrigEnv_setAdd, METH_O, "Sets add factor."},
    {"setSub", (PyCFunction)TrigEnv_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)TrigEnv_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python type callbacks for the concrete trigger adapter. */
static PyType_Slot TrigEnvType_slots[] =
{
    {Py_tp_dealloc, TrigEnv_dealloc},
    {Py_tp_doc, "TrigEnv objects. Starts an envelope on a trigger signal."},
    {Py_tp_traverse, TrigEnv_traverse},
    {Py_tp_clear, TrigEnv_clear},
    {Py_tp_methods, TrigEnv_methods},
    {Py_tp_members, TrigEnv_members},
    {Py_tp_getset, TrigEnv_getset},
    {Py_nb_add, TrigEnv_add},
    {Py_nb_subtract, TrigEnv_sub},
    {Py_nb_multiply, TrigEnv_multiply},
    {Py_nb_true_divide, TrigEnv_div},
    {Py_nb_inplace_add, TrigEnv_inplace_add},
    {Py_nb_inplace_subtract, TrigEnv_inplace_sub},
    {Py_nb_inplace_multiply, TrigEnv_inplace_multiply},
    {Py_nb_inplace_true_divide, TrigEnv_inplace_div},
    {Py_tp_new, TrigEnv_new},
    {0, NULL}
};

/* Heap type definition for the concrete trigger adapter. */
static PyType_Spec TrigEnvType_spec =
{
    "_pyo.TrigEnv_base",
    sizeof(TrigEnv),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TrigEnvType_slots
};

PyTypeObject *
PyoCreateTrigEnvType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TrigEnvType_spec, NULL);
}

/*********************************************************************************************/
/* TrigLinseg *********************************************************************************/
/*********************************************************************************************/
/* Python providers and callbacks around concrete native TrigLinseg state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    TriggerStream *trig_stream;
    PyObject *pointslist;
    asig_trig_linseg dsp;
} TrigLinseg;

static void TrigLinseg_compute(TrigLinseg *self)
{
    asig_trig_linseg_process(&self->dsp);
}

static int TrigLinseg_traverse(TrigLinseg *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->trig_stream);
    Py_VISIT(self->pointslist);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int TrigLinseg_clear(TrigLinseg *self)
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

    asig_trig_linseg_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->trig_stream);
    Py_CLEAR(self->pointslist);
    Py_CLEAR(self->server);

    return 0;
}

static void TrigLinseg_dealloc(TrigLinseg *self)
{
    pyo_GC_UNTRACK(self);
    TrigLinseg_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * TrigLinseg_getServer(TrigLinseg *self)
{
    GET_SERVER
}

static PyObject * TrigLinseg_getStream(TrigLinseg *self)
{
    GET_STREAM
}

static PyObject * TrigLinseg_play(TrigLinseg *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * TrigLinseg_stop(TrigLinseg *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * TrigLinseg_setMul(TrigLinseg *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * TrigLinseg_setAdd(TrigLinseg *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * TrigLinseg_setSub(TrigLinseg *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * TrigLinseg_setDiv(TrigLinseg *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * TrigLinseg_multiply(TrigLinseg *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * TrigLinseg_add(TrigLinseg *self, PyObject *arg)
{
    ADD
}

static PyObject * TrigLinseg_sub(TrigLinseg *self, PyObject *arg)
{
    SUB
}

static PyObject * TrigLinseg_div(TrigLinseg *self, PyObject *arg)
{
    DIV
}

static PyObject * TrigLinseg_inplace_multiply(TrigLinseg *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * TrigLinseg_inplace_add(TrigLinseg *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * TrigLinseg_inplace_sub(TrigLinseg *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * TrigLinseg_inplace_div(TrigLinseg *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * TrigLinseg_get_mul(TrigLinseg *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int TrigLinseg_set_mul(TrigLinseg *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigLinseg_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TrigLinseg_get_add(TrigLinseg *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int TrigLinseg_set_add(TrigLinseg *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigLinseg_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TrigLinseg_getTriggerStream(TrigLinseg *self)
{
    GET_TRIGGER_STREAM
}

static void TrigLinseg_apply_input(void *object, double value, const asig_stream *source)
{
    trig_error(asig_trig_linseg_set_input(object, value, source));
}

static PyObject * TrigLinseg_setInput(TrigLinseg *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, TrigLinseg_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * TrigLinseg_get_input(TrigLinseg *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int TrigLinseg_set_input(TrigLinseg *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = TrigLinseg_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TrigLinseg_setList(TrigLinseg *self, PyObject *arg)
{
    Py_ssize_t count;
    MYFLT *values = trig_points(arg, &count);
    if (!values)
    {
        return NULL;
    }

    asig_status status = asig_trig_linseg_set_points(&self->dsp, values, values + count, (size_t)count);
    PyMem_Free(values);
    if (trig_error(status) < 0)
    {
        return NULL;
    }

    Py_INCREF(arg);
    Py_XSETREF(self->pointslist, arg);
    Py_RETURN_NONE;
}

static PyObject * TrigLinseg_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_list = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    static char *keywords[] = {"input", "list", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OO|OO", keywords, &arg_input, &arg_list, &arg_mul, &arg_add))
    {
        return NULL;
    }

    TrigLinseg *self = (TrigLinseg *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (trig_error(
        asig_trig_linseg_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            asig_server_get_buffer_size( server ),
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = TrigLinseg_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_list)
    {
        PyObject *result = TrigLinseg_setList(self, arg_list);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = TrigLinseg_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = TrigLinseg_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    PyTypeObject *trigger_type = PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM);
    self->trig_stream = (TriggerStream *)trigger_type->tp_alloc(trigger_type, 0);
    if (!self->trig_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    TriggerStream_setData(self->trig_stream, self->dsp.trigs_buffer);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TrigLinseg_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed control properties. */
/* Python type metadata for TrigLinseg_getset. */
static PyGetSetDef TrigLinseg_getset[] =
{
    {"input", (getter)TrigLinseg_get_input, (setter)TrigLinseg_set_input, NULL, NULL},
    {"mul", (getter)TrigLinseg_get_mul, (setter)TrigLinseg_set_mul, NULL, NULL},
    {"add", (getter)TrigLinseg_get_add, (setter)TrigLinseg_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for TrigLinseg_members. */
static PyMemberDef TrigLinseg_members[] =
{
    {"server", T_OBJECT_EX, offsetof(TrigLinseg, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(TrigLinseg, stream), READONLY, "Stream object."},
    {"trig_stream", T_OBJECT_EX, offsetof(TrigLinseg, trig_stream), READONLY, "Trigger Stream object."},
    {"pointslist", T_OBJECT_EX, offsetof(TrigLinseg, pointslist), READONLY, "List of target points."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrigLinseg_methods. */
static PyMethodDef TrigLinseg_methods[] =
{
    {"getServer", (PyCFunction)TrigLinseg_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TrigLinseg_getStream, METH_NOARGS, "Returns stream object."},
    {"_getTriggerStream", (PyCFunction)TrigLinseg_getTriggerStream, METH_NOARGS, "Returns trigger stream object."},
    {"play", (PyCFunction)TrigLinseg_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)TrigLinseg_stop, METH_VARARGS | METH_KEYWORDS, "Starts fadeout and stops computing."},
    {"setList", (PyCFunction)TrigLinseg_setList, METH_O, "Sets target points list."},
    {"setMul", (PyCFunction)TrigLinseg_setMul, METH_O, "Sets TrigLinseg mul factor."},
    {"setAdd", (PyCFunction)TrigLinseg_setAdd, METH_O, "Sets TrigLinseg add factor."},
    {"setSub", (PyCFunction)TrigLinseg_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)TrigLinseg_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrigLinsegType_slots. */
static PyType_Slot TrigLinsegType_slots[] =
{
    {Py_tp_dealloc, TrigLinseg_dealloc},
    {Py_tp_doc, "TrigLinseg objects. Generates a linear segments break-points line."},
    {Py_tp_traverse, TrigLinseg_traverse},
    {Py_tp_clear, TrigLinseg_clear},
    {Py_tp_methods, TrigLinseg_methods},
    {Py_tp_members, TrigLinseg_members},
    {Py_nb_add, TrigLinseg_add},
    {Py_nb_subtract, TrigLinseg_sub},
    {Py_nb_multiply, TrigLinseg_multiply},
    {Py_nb_true_divide, TrigLinseg_div},
    {Py_nb_inplace_add, TrigLinseg_inplace_add},
    {Py_nb_inplace_subtract, TrigLinseg_inplace_sub},
    {Py_nb_inplace_multiply, TrigLinseg_inplace_multiply},
    {Py_nb_inplace_true_divide, TrigLinseg_inplace_div},
    {Py_tp_getset, TrigLinseg_getset},
    {Py_tp_new, TrigLinseg_new},
    {0, NULL}
};

/* Python type metadata for TrigLinsegType_spec. */
static PyType_Spec TrigLinsegType_spec =
{
    "_pyo.TrigLinseg_base",
    sizeof(TrigLinseg),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TrigLinsegType_slots
};

PyTypeObject * PyoCreateTrigLinsegType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TrigLinsegType_spec, NULL);
}

/*********************************************************************************************/
/* TrigExpseg *********************************************************************************/
/*********************************************************************************************/
/* Python providers and callbacks around concrete native TrigExpseg state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    TriggerStream *trig_stream;
    PyObject *pointslist;
    asig_trig_expseg dsp;
} TrigExpseg;

static void TrigExpseg_compute(TrigExpseg *self)
{
    asig_trig_expseg_process(&self->dsp);
}

static int TrigExpseg_traverse(TrigExpseg *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->trig_stream);
    Py_VISIT(self->pointslist);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int TrigExpseg_clear(TrigExpseg *self)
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

    asig_trig_expseg_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->trig_stream);
    Py_CLEAR(self->pointslist);
    Py_CLEAR(self->server);

    return 0;
}

static void TrigExpseg_dealloc(TrigExpseg *self)
{
    pyo_GC_UNTRACK(self);
    TrigExpseg_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * TrigExpseg_getServer(TrigExpseg *self)
{
    GET_SERVER
}

static PyObject * TrigExpseg_getStream(TrigExpseg *self)
{
    GET_STREAM
}

static PyObject * TrigExpseg_play(TrigExpseg *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * TrigExpseg_stop(TrigExpseg *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * TrigExpseg_setMul(TrigExpseg *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * TrigExpseg_setAdd(TrigExpseg *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * TrigExpseg_setSub(TrigExpseg *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * TrigExpseg_setDiv(TrigExpseg *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * TrigExpseg_multiply(TrigExpseg *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * TrigExpseg_add(TrigExpseg *self, PyObject *arg)
{
    ADD
}

static PyObject * TrigExpseg_sub(TrigExpseg *self, PyObject *arg)
{
    SUB
}

static PyObject * TrigExpseg_div(TrigExpseg *self, PyObject *arg)
{
    DIV
}

static PyObject * TrigExpseg_inplace_multiply(TrigExpseg *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * TrigExpseg_inplace_add(TrigExpseg *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * TrigExpseg_inplace_sub(TrigExpseg *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * TrigExpseg_inplace_div(TrigExpseg *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * TrigExpseg_get_mul(TrigExpseg *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int TrigExpseg_set_mul(TrigExpseg *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigExpseg_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TrigExpseg_get_add(TrigExpseg *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int TrigExpseg_set_add(TrigExpseg *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigExpseg_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TrigExpseg_getTriggerStream(TrigExpseg *self)
{
    GET_TRIGGER_STREAM
}

static void TrigExpseg_apply_input(void *object, double value, const asig_stream *source)
{
    trig_error(asig_trig_expseg_set_input(object, value, source));
}

static PyObject * TrigExpseg_setInput(TrigExpseg *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, TrigExpseg_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * TrigExpseg_get_input(TrigExpseg *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int TrigExpseg_set_input(TrigExpseg *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = TrigExpseg_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TrigExpseg_setList(TrigExpseg *self, PyObject *arg)
{
    Py_ssize_t count;
    MYFLT *values = trig_points(arg, &count);
    if (!values)
    {
        return NULL;
    }

    asig_status status = asig_trig_expseg_set_points(&self->dsp, values, values + count, (size_t)count);
    PyMem_Free(values);
    if (trig_error(status) < 0)
    {
        return NULL;
    }

    Py_INCREF(arg);
    Py_XSETREF(self->pointslist, arg);
    Py_RETURN_NONE;
}

static PyObject * TrigExpseg_setExp(TrigExpseg *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || (!isfinite(value)))
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_ValueError, "Invalid trigger processor configuration.");
        }

        return NULL;
    }

    if (trig_error(asig_trig_expseg_set_shape(&self->dsp, value, self->dsp.inverse_tmp)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject * TrigExpseg_setInverse(TrigExpseg *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred() || (value != 0 && value != 1))
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_ValueError, "Invalid trigger processor configuration.");
        }

        return NULL;
    }

    if (trig_error(asig_trig_expseg_set_shape(&self->dsp, self->dsp.exp_tmp, (int)value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject * TrigExpseg_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_list = NULL;
    PyObject *arg_exp = NULL;
    PyObject *arg_inverse = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    static char *keywords[] = {"input", "list", "exp", "inverse", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO|OOOO",
        keywords,
        &arg_input,
        &arg_list,
        &arg_exp,
        &arg_inverse,
        &arg_mul,
        &arg_add
    ))
    {
        return NULL;
    }

    TrigExpseg *self = (TrigExpseg *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (trig_error(
        asig_trig_expseg_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            asig_server_get_buffer_size( server ),
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = TrigExpseg_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_list)
    {
        PyObject *result = TrigExpseg_setList(self, arg_list);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_exp)
    {
        PyObject *result = TrigExpseg_setExp(self, arg_exp);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_inverse)
    {
        PyObject *result = TrigExpseg_setInverse(self, arg_inverse);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = TrigExpseg_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = TrigExpseg_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    PyTypeObject *trigger_type = PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM);
    self->trig_stream = (TriggerStream *)trigger_type->tp_alloc(trigger_type, 0);
    if (!self->trig_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    TriggerStream_setData(self->trig_stream, self->dsp.trigs_buffer);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TrigExpseg_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed control properties. */
/* Python type metadata for TrigExpseg_getset. */
static PyGetSetDef TrigExpseg_getset[] =
{
    {"input", (getter)TrigExpseg_get_input, (setter)TrigExpseg_set_input, NULL, NULL},
    {"mul", (getter)TrigExpseg_get_mul, (setter)TrigExpseg_set_mul, NULL, NULL},
    {"add", (getter)TrigExpseg_get_add, (setter)TrigExpseg_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for TrigExpseg_members. */
static PyMemberDef TrigExpseg_members[] =
{
    {"server", T_OBJECT_EX, offsetof(TrigExpseg, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(TrigExpseg, stream), READONLY, "Stream object."},
    {"trig_stream", T_OBJECT_EX, offsetof(TrigExpseg, trig_stream), READONLY, "Trigger Stream object."},
    {"pointslist", T_OBJECT_EX, offsetof(TrigExpseg, pointslist), READONLY, "List of target points."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrigExpseg_methods. */
static PyMethodDef TrigExpseg_methods[] =
{
    {"getServer", (PyCFunction)TrigExpseg_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TrigExpseg_getStream, METH_NOARGS, "Returns stream object."},
    {"_getTriggerStream", (PyCFunction)TrigExpseg_getTriggerStream, METH_NOARGS, "Returns trigger stream object."},
    {"play", (PyCFunction)TrigExpseg_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)TrigExpseg_stop, METH_VARARGS | METH_KEYWORDS, "Starts fadeout and stops computing."},
    {"setList", (PyCFunction)TrigExpseg_setList, METH_O, "Sets target points list."},
    {"setExp", (PyCFunction)TrigExpseg_setExp, METH_O, "Sets exponent factor."},
    {"setInverse", (PyCFunction)TrigExpseg_setInverse, METH_O, "Sets inverse factor."},
    {"setMul", (PyCFunction)TrigExpseg_setMul, METH_O, "Sets TrigExpseg mul factor."},
    {"setAdd", (PyCFunction)TrigExpseg_setAdd, METH_O, "Sets TrigExpseg add factor."},
    {"setSub", (PyCFunction)TrigExpseg_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)TrigExpseg_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrigExpsegType_slots. */
static PyType_Slot TrigExpsegType_slots[] =
{
    {Py_tp_dealloc, TrigExpseg_dealloc},
    {Py_tp_doc, "TrigExpseg objects. Generates a linear segments break-points line."},
    {Py_tp_traverse, TrigExpseg_traverse},
    {Py_tp_clear, TrigExpseg_clear},
    {Py_tp_methods, TrigExpseg_methods},
    {Py_tp_members, TrigExpseg_members},
    {Py_nb_add, TrigExpseg_add},
    {Py_nb_subtract, TrigExpseg_sub},
    {Py_nb_multiply, TrigExpseg_multiply},
    {Py_nb_true_divide, TrigExpseg_div},
    {Py_nb_inplace_add, TrigExpseg_inplace_add},
    {Py_nb_inplace_subtract, TrigExpseg_inplace_sub},
    {Py_nb_inplace_multiply, TrigExpseg_inplace_multiply},
    {Py_nb_inplace_true_divide, TrigExpseg_inplace_div},
    {Py_tp_getset, TrigExpseg_getset},
    {Py_tp_new, TrigExpseg_new},
    {0, NULL}
};

/* Python type metadata for TrigExpsegType_spec. */
static PyType_Spec TrigExpsegType_spec =
{
    "_pyo.TrigExpseg_base",
    sizeof(TrigExpseg),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TrigExpsegType_slots
};

PyTypeObject * PyoCreateTrigExpsegType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TrigExpsegType_spec, NULL);
}

/****************/
/**** TrigXnoise *****/
/****************/
/* Python providers and callbacks around concrete native TrigXnoise state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter x1;
    AsigParameter x2;
    asig_trig_xnoise dsp;
} TrigXnoise;

static void TrigXnoise_compute(TrigXnoise *self)
{
    asig_trig_xnoise_process(&self->dsp);
}

static int TrigXnoise_traverse(TrigXnoise *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->x1.object);
    Py_VISIT(self->x1.stream);
    Py_VISIT(self->x2.object);
    Py_VISIT(self->x2.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int TrigXnoise_clear(TrigXnoise *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_trig_xnoise_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->x1);
    Asig_ClearParameter(&self->x2);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void TrigXnoise_dealloc(TrigXnoise *self)
{
    pyo_GC_UNTRACK(self);
    TrigXnoise_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * TrigXnoise_getServer(TrigXnoise *self)
{
    GET_SERVER
}

static PyObject * TrigXnoise_getStream(TrigXnoise *self)
{
    GET_STREAM
}

static PyObject * TrigXnoise_play(TrigXnoise *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * TrigXnoise_stop(TrigXnoise *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * TrigXnoise_out(TrigXnoise *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * TrigXnoise_setMul(TrigXnoise *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * TrigXnoise_setAdd(TrigXnoise *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * TrigXnoise_setSub(TrigXnoise *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * TrigXnoise_setDiv(TrigXnoise *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * TrigXnoise_multiply(TrigXnoise *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * TrigXnoise_add(TrigXnoise *self, PyObject *arg)
{
    ADD
}

static PyObject * TrigXnoise_sub(TrigXnoise *self, PyObject *arg)
{
    SUB
}

static PyObject * TrigXnoise_div(TrigXnoise *self, PyObject *arg)
{
    DIV
}

static PyObject * TrigXnoise_inplace_multiply(TrigXnoise *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * TrigXnoise_inplace_add(TrigXnoise *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * TrigXnoise_inplace_sub(TrigXnoise *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * TrigXnoise_inplace_div(TrigXnoise *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * TrigXnoise_get_mul(TrigXnoise *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int TrigXnoise_set_mul(TrigXnoise *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigXnoise_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TrigXnoise_get_add(TrigXnoise *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int TrigXnoise_set_add(TrigXnoise *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigXnoise_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void TrigXnoise_apply_input(void *object, double value, const asig_stream *source)
{
    trig_error(asig_trig_xnoise_set_input(object, value, source));
}

static PyObject * TrigXnoise_setInput(TrigXnoise *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, TrigXnoise_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * TrigXnoise_get_input(TrigXnoise *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int TrigXnoise_set_input(TrigXnoise *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = TrigXnoise_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void TrigXnoise_apply_x1(void *object, double value, const asig_stream *source)
{
    trig_error(asig_trig_xnoise_set_x1(object, value, source));
}

static PyObject * TrigXnoise_setX1(TrigXnoise *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->x1, TrigXnoise_apply_x1, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * TrigXnoise_get_x1(TrigXnoise *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->x1, self->dsp.x1);
}

static int TrigXnoise_set_x1(TrigXnoise *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = TrigXnoise_setX1(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void TrigXnoise_apply_x2(void *object, double value, const asig_stream *source)
{
    trig_error(asig_trig_xnoise_set_x2(object, value, source));
}

static PyObject * TrigXnoise_setX2(TrigXnoise *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->x2, TrigXnoise_apply_x2, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * TrigXnoise_get_x2(TrigXnoise *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->x2, self->dsp.x2);
}

static int TrigXnoise_set_x2(TrigXnoise *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = TrigXnoise_setX2(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TrigXnoise_setType(TrigXnoise *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred() || value < 0 || value > 12)
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_ValueError, "Distribution must be between 0 and 12.");
        }

        return NULL;
    }

    asig_trig_xnoise_set_type(&self->dsp, (int)value);
    Py_RETURN_NONE;
}

static PyObject * TrigXnoise_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_type = NULL;
    PyObject *arg_x1 = NULL;
    PyObject *arg_x2 = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    static char *keywords[] = {"input", "type", "x1", "x2", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOOO",
        keywords,
        &arg_input,
        &arg_type,
        &arg_x1,
        &arg_x2,
        &arg_mul,
        &arg_add
    ))
    {
        return NULL;
    }

    TrigXnoise *self = (TrigXnoise *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (trig_error(
        asig_trig_xnoise_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            asig_server_get_buffer_size( server ),
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = TrigXnoise_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_type)
    {
        PyObject *result = TrigXnoise_setType(self, arg_type);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_x1)
    {
        PyObject *result = TrigXnoise_setX1(self, arg_x1);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_x2)
    {
        PyObject *result = TrigXnoise_setX2(self, arg_x2);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = TrigXnoise_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = TrigXnoise_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        Py_DECREF(self);
        return NULL;
    }

    Server_generateSeed((Server *)self->server, TRIGXNOISE_ID);
    asig_trig_xnoise_set_random_state(&self->dsp, &state->rand_seed);
    asig_trig_xnoise_reset_random(&self->dsp);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TrigXnoise_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed control properties. */
/* Python type metadata for TrigXnoise_getset. */
static PyGetSetDef TrigXnoise_getset[] =
{
    {"input", (getter)TrigXnoise_get_input, (setter)TrigXnoise_set_input, NULL, NULL},
    {"x1", (getter)TrigXnoise_get_x1, (setter)TrigXnoise_set_x1, NULL, NULL},
    {"x2", (getter)TrigXnoise_get_x2, (setter)TrigXnoise_set_x2, NULL, NULL},
    {"mul", (getter)TrigXnoise_get_mul, (setter)TrigXnoise_set_mul, NULL, NULL},
    {"add", (getter)TrigXnoise_get_add, (setter)TrigXnoise_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for TrigXnoise_members. */
static PyMemberDef TrigXnoise_members[] =
{
    {"server", T_OBJECT_EX, offsetof(TrigXnoise, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(TrigXnoise, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrigXnoise_methods. */
static PyMethodDef TrigXnoise_methods[] =
{
    {"getServer", (PyCFunction)TrigXnoise_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TrigXnoise_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)TrigXnoise_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)TrigXnoise_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)TrigXnoise_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setType", (PyCFunction)TrigXnoise_setType, METH_O, "Sets distribution type."},
    {"setX1", (PyCFunction)TrigXnoise_setX1, METH_O, "Sets first param."},
    {"setX2", (PyCFunction)TrigXnoise_setX2, METH_O, "Sets second param."},
    {"setMul", (PyCFunction)TrigXnoise_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)TrigXnoise_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)TrigXnoise_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)TrigXnoise_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrigXnoiseType_slots. */
static PyType_Slot TrigXnoiseType_slots[] =
{
    {Py_tp_dealloc, TrigXnoise_dealloc},
    {Py_tp_doc, "TrigXnoise objects. Periodically generates a new random value."},
    {Py_tp_traverse, TrigXnoise_traverse},
    {Py_tp_clear, TrigXnoise_clear},
    {Py_tp_methods, TrigXnoise_methods},
    {Py_tp_members, TrigXnoise_members},
    {Py_nb_add, TrigXnoise_add},
    {Py_nb_subtract, TrigXnoise_sub},
    {Py_nb_multiply, TrigXnoise_multiply},
    {Py_nb_true_divide, TrigXnoise_div},
    {Py_nb_inplace_add, TrigXnoise_inplace_add},
    {Py_nb_inplace_subtract, TrigXnoise_inplace_sub},
    {Py_nb_inplace_multiply, TrigXnoise_inplace_multiply},
    {Py_nb_inplace_true_divide, TrigXnoise_inplace_div},
    {Py_tp_getset, TrigXnoise_getset},
    {Py_tp_new, TrigXnoise_new},
    {0, NULL}
};

/* Python type metadata for TrigXnoiseType_spec. */
static PyType_Spec TrigXnoiseType_spec =
{
    "_pyo.TrigXnoise_base",
    sizeof(TrigXnoise),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TrigXnoiseType_slots
};

PyTypeObject * PyoCreateTrigXnoiseType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TrigXnoiseType_spec, NULL);
}

/****************/
/**** TrigXnoiseMidi *****/
/****************/
/* Python providers and callbacks around concrete native TrigXnoiseMidi state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter x1;
    AsigParameter x2;
    asig_trig_xnoise_midi dsp;
} TrigXnoiseMidi;

static void TrigXnoiseMidi_compute(TrigXnoiseMidi *self)
{
    asig_trig_xnoise_midi_process(&self->dsp);
}

static int TrigXnoiseMidi_traverse(TrigXnoiseMidi *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->x1.object);
    Py_VISIT(self->x1.stream);
    Py_VISIT(self->x2.object);
    Py_VISIT(self->x2.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int TrigXnoiseMidi_clear(TrigXnoiseMidi *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_trig_xnoise_midi_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->x1);
    Asig_ClearParameter(&self->x2);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void TrigXnoiseMidi_dealloc(TrigXnoiseMidi *self)
{
    pyo_GC_UNTRACK(self);
    TrigXnoiseMidi_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * TrigXnoiseMidi_getServer(TrigXnoiseMidi *self)
{
    GET_SERVER
}

static PyObject * TrigXnoiseMidi_getStream(TrigXnoiseMidi *self)
{
    GET_STREAM
}

static PyObject * TrigXnoiseMidi_play(TrigXnoiseMidi *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * TrigXnoiseMidi_stop(TrigXnoiseMidi *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * TrigXnoiseMidi_out(TrigXnoiseMidi *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * TrigXnoiseMidi_setMul(TrigXnoiseMidi *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * TrigXnoiseMidi_setAdd(TrigXnoiseMidi *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * TrigXnoiseMidi_setSub(TrigXnoiseMidi *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * TrigXnoiseMidi_setDiv(TrigXnoiseMidi *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * TrigXnoiseMidi_multiply(TrigXnoiseMidi *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * TrigXnoiseMidi_add(TrigXnoiseMidi *self, PyObject *arg)
{
    ADD
}

static PyObject * TrigXnoiseMidi_sub(TrigXnoiseMidi *self, PyObject *arg)
{
    SUB
}

static PyObject * TrigXnoiseMidi_div(TrigXnoiseMidi *self, PyObject *arg)
{
    DIV
}

static PyObject * TrigXnoiseMidi_inplace_multiply(TrigXnoiseMidi *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * TrigXnoiseMidi_inplace_add(TrigXnoiseMidi *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * TrigXnoiseMidi_inplace_sub(TrigXnoiseMidi *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * TrigXnoiseMidi_inplace_div(TrigXnoiseMidi *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * TrigXnoiseMidi_get_mul(TrigXnoiseMidi *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int TrigXnoiseMidi_set_mul(TrigXnoiseMidi *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigXnoiseMidi_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TrigXnoiseMidi_get_add(TrigXnoiseMidi *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int TrigXnoiseMidi_set_add(TrigXnoiseMidi *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigXnoiseMidi_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void TrigXnoiseMidi_apply_input(void *object, double value, const asig_stream *source)
{
    trig_error(asig_trig_xnoise_midi_set_input(object, value, source));
}

static PyObject * TrigXnoiseMidi_setInput(TrigXnoiseMidi *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, TrigXnoiseMidi_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * TrigXnoiseMidi_get_input(TrigXnoiseMidi *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int TrigXnoiseMidi_set_input(TrigXnoiseMidi *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = TrigXnoiseMidi_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void TrigXnoiseMidi_apply_x1(void *object, double value, const asig_stream *source)
{
    trig_error(asig_trig_xnoise_midi_set_x1(object, value, source));
}

static PyObject * TrigXnoiseMidi_setX1(TrigXnoiseMidi *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->x1, TrigXnoiseMidi_apply_x1, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * TrigXnoiseMidi_get_x1(TrigXnoiseMidi *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->x1, self->dsp.x1);
}

static int TrigXnoiseMidi_set_x1(TrigXnoiseMidi *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = TrigXnoiseMidi_setX1(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void TrigXnoiseMidi_apply_x2(void *object, double value, const asig_stream *source)
{
    trig_error(asig_trig_xnoise_midi_set_x2(object, value, source));
}

static PyObject * TrigXnoiseMidi_setX2(TrigXnoiseMidi *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->x2, TrigXnoiseMidi_apply_x2, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * TrigXnoiseMidi_get_x2(TrigXnoiseMidi *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->x2, self->dsp.x2);
}

static int TrigXnoiseMidi_set_x2(TrigXnoiseMidi *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = TrigXnoiseMidi_setX2(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TrigXnoiseMidi_setType(TrigXnoiseMidi *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred() || value < 0 || value > 12)
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_ValueError, "Distribution must be between 0 and 12.");
        }

        return NULL;
    }

    asig_trig_xnoise_midi_set_type(&self->dsp, (int)value);
    Py_RETURN_NONE;
}

static PyObject * TrigXnoiseMidi_setScale(TrigXnoiseMidi *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred() || (value < 0 || value > 2))
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_ValueError, "Invalid trigger processor configuration.");
        }

        return NULL;
    }

    if (trig_error(
        asig_trig_xnoise_midi_set_mapping(&self->dsp, (int)value, self->dsp.range_min, self->dsp.range_max)
    ) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject * TrigXnoiseMidi_setRange(TrigXnoiseMidi *self, PyObject *arg)
{
    if (!PyTuple_Check(arg) || PyTuple_GET_SIZE(arg) != 2)
    {
        PyErr_SetString(PyExc_TypeError, "Expected a two-element MIDI range tuple.");
        return NULL;
    }

    long minimum = PyLong_AsLong(PyTuple_GET_ITEM(arg, 0));
    long maximum = PyLong_AsLong(PyTuple_GET_ITEM(arg, 1));
    if (PyErr_Occurred() || minimum < INT_MIN || minimum > INT_MAX || maximum < INT_MIN || maximum > INT_MAX)
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_ValueError, "MIDI range endpoints must fit signed int.");
        }

        return NULL;
    }

    if (trig_error(asig_trig_xnoise_midi_set_mapping(&self->dsp, self->dsp.scale, (int)minimum, (int)maximum)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject * TrigXnoiseMidi_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_type = NULL;
    PyObject *arg_x1 = NULL;
    PyObject *arg_x2 = NULL;
    PyObject *arg_scale = NULL;
    PyObject *arg_range = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    static char *keywords[] = {"input", "type", "x1", "x2", "scale", "range", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOOOOO",
        keywords,
        &arg_input,
        &arg_type,
        &arg_x1,
        &arg_x2,
        &arg_scale,
        &arg_range,
        &arg_mul,
        &arg_add
    ))
    {
        return NULL;
    }

    TrigXnoiseMidi *self = (TrigXnoiseMidi *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (trig_error(
        asig_trig_xnoise_midi_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            asig_server_get_buffer_size( server ),
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = TrigXnoiseMidi_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_type)
    {
        PyObject *result = TrigXnoiseMidi_setType(self, arg_type);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_x1)
    {
        PyObject *result = TrigXnoiseMidi_setX1(self, arg_x1);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_x2)
    {
        PyObject *result = TrigXnoiseMidi_setX2(self, arg_x2);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_scale)
    {
        PyObject *result = TrigXnoiseMidi_setScale(self, arg_scale);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_range)
    {
        PyObject *result = TrigXnoiseMidi_setRange(self, arg_range);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = TrigXnoiseMidi_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = TrigXnoiseMidi_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        Py_DECREF(self);
        return NULL;
    }

    Server_generateSeed((Server *)self->server, TRIGXNOISEMIDI_ID);
    asig_trig_xnoise_midi_set_random_state(&self->dsp, &state->rand_seed);
    asig_trig_xnoise_midi_reset_random(&self->dsp);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TrigXnoiseMidi_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed control properties. */
/* Python type metadata for TrigXnoiseMidi_getset. */
static PyGetSetDef TrigXnoiseMidi_getset[] =
{
    {"input", (getter)TrigXnoiseMidi_get_input, (setter)TrigXnoiseMidi_set_input, NULL, NULL},
    {"x1", (getter)TrigXnoiseMidi_get_x1, (setter)TrigXnoiseMidi_set_x1, NULL, NULL},
    {"x2", (getter)TrigXnoiseMidi_get_x2, (setter)TrigXnoiseMidi_set_x2, NULL, NULL},
    {"mul", (getter)TrigXnoiseMidi_get_mul, (setter)TrigXnoiseMidi_set_mul, NULL, NULL},
    {"add", (getter)TrigXnoiseMidi_get_add, (setter)TrigXnoiseMidi_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for TrigXnoiseMidi_members. */
static PyMemberDef TrigXnoiseMidi_members[] =
{
    {"server", T_OBJECT_EX, offsetof(TrigXnoiseMidi, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(TrigXnoiseMidi, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrigXnoiseMidi_methods. */
static PyMethodDef TrigXnoiseMidi_methods[] =
{
    {"getServer", (PyCFunction)TrigXnoiseMidi_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TrigXnoiseMidi_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)TrigXnoiseMidi_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)TrigXnoiseMidi_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)TrigXnoiseMidi_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setType", (PyCFunction)TrigXnoiseMidi_setType, METH_O, "Sets distribution type."},
    {"setScale", (PyCFunction)TrigXnoiseMidi_setScale, METH_O, "Sets output scale."},
    {"setRange", (PyCFunction)TrigXnoiseMidi_setRange, METH_VARARGS, "Sets range in midi notes (min, max)."},
    {"setX1", (PyCFunction)TrigXnoiseMidi_setX1, METH_O, "Sets first param."},
    {"setX2", (PyCFunction)TrigXnoiseMidi_setX2, METH_O, "Sets second param."},
    {"setMul", (PyCFunction)TrigXnoiseMidi_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)TrigXnoiseMidi_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)TrigXnoiseMidi_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)TrigXnoiseMidi_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrigXnoiseMidiType_slots. */
static PyType_Slot TrigXnoiseMidiType_slots[] =
{
    {Py_tp_dealloc, TrigXnoiseMidi_dealloc},
    {Py_tp_doc, "TrigXnoiseMidi objects. Periodically generates a new random value."},
    {Py_tp_traverse, TrigXnoiseMidi_traverse},
    {Py_tp_clear, TrigXnoiseMidi_clear},
    {Py_tp_methods, TrigXnoiseMidi_methods},
    {Py_tp_members, TrigXnoiseMidi_members},
    {Py_nb_add, TrigXnoiseMidi_add},
    {Py_nb_subtract, TrigXnoiseMidi_sub},
    {Py_nb_multiply, TrigXnoiseMidi_multiply},
    {Py_nb_true_divide, TrigXnoiseMidi_div},
    {Py_nb_inplace_add, TrigXnoiseMidi_inplace_add},
    {Py_nb_inplace_subtract, TrigXnoiseMidi_inplace_sub},
    {Py_nb_inplace_multiply, TrigXnoiseMidi_inplace_multiply},
    {Py_nb_inplace_true_divide, TrigXnoiseMidi_inplace_div},
    {Py_tp_getset, TrigXnoiseMidi_getset},
    {Py_tp_new, TrigXnoiseMidi_new},
    {0, NULL}
};

/* Python type metadata for TrigXnoiseMidiType_spec. */
static PyType_Spec TrigXnoiseMidiType_spec =
{
    "_pyo.TrigXnoiseMidi_base",
    sizeof(TrigXnoiseMidi),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TrigXnoiseMidiType_slots
};

PyTypeObject * PyoCreateTrigXnoiseMidiType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TrigXnoiseMidiType_spec, NULL);
}

/***************************************************/
/******* Counter ***********/
/***************************************************/
/* Python providers and callbacks around concrete native Counter state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    asig_counter dsp;
} Counter;

static void Counter_compute(Counter *self)
{
    asig_counter_process(&self->dsp);
}

static int Counter_traverse(Counter *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Counter_clear(Counter *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_counter_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Counter_dealloc(Counter *self)
{
    pyo_GC_UNTRACK(self);
    Counter_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * Counter_getServer(Counter *self)
{
    GET_SERVER
}

static PyObject * Counter_getStream(Counter *self)
{
    GET_STREAM
}

static PyObject * Counter_play(Counter *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * Counter_stop(Counter *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * Counter_setMul(Counter *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * Counter_setAdd(Counter *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Counter_setSub(Counter *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Counter_setDiv(Counter *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * Counter_multiply(Counter *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * Counter_add(Counter *self, PyObject *arg)
{
    ADD
}

static PyObject * Counter_sub(Counter *self, PyObject *arg)
{
    SUB
}

static PyObject * Counter_div(Counter *self, PyObject *arg)
{
    DIV
}

static PyObject * Counter_inplace_multiply(Counter *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * Counter_inplace_add(Counter *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * Counter_inplace_sub(Counter *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * Counter_inplace_div(Counter *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * Counter_get_mul(Counter *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Counter_set_mul(Counter *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Counter_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Counter_get_add(Counter *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Counter_set_add(Counter *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Counter_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Counter_apply_input(void *object, double value, const asig_stream *source)
{
    trig_error(asig_counter_set_input(object, value, source));
}

static PyObject * Counter_setInput(Counter *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, Counter_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Counter_get_input(Counter *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int Counter_set_input(Counter *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = Counter_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Counter_setMin(Counter *self, PyObject *arg)
{
    int64_t value = PyLong_AsLongLong(arg);
    if (PyErr_Occurred() || (0))
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_ValueError, "Invalid trigger processor configuration.");
        }

        return NULL;
    }

    if (trig_error(asig_counter_configure(&self->dsp, value, self->dsp.max, self->dsp.dir)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject * Counter_setMax(Counter *self, PyObject *arg)
{
    int64_t value = PyLong_AsLongLong(arg);
    if (PyErr_Occurred() || (0))
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_ValueError, "Invalid trigger processor configuration.");
        }

        return NULL;
    }

    if (trig_error(asig_counter_configure(&self->dsp, self->dsp.min, value, self->dsp.dir)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject * Counter_setDir(Counter *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred() || (value < 0 || value > 2))
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_ValueError, "Invalid trigger processor configuration.");
        }

        return NULL;
    }

    if (trig_error(asig_counter_configure(&self->dsp, self->dsp.min, self->dsp.max, (int)value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject * Counter_reset(Counter *self, PyObject *arg)
{
    int64_t value = arg == Py_None ? 0 : PyLong_AsLongLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    asig_counter_reset(&self->dsp, value, arg == Py_None);
    Py_RETURN_NONE;
}

static PyObject * Counter_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_min = NULL;
    PyObject *arg_max = NULL;
    PyObject *arg_dir = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    static char *keywords[] = {"input", "min", "max", "dir", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOOO",
        keywords,
        &arg_input,
        &arg_min,
        &arg_max,
        &arg_dir,
        &arg_mul,
        &arg_add
    ))
    {
        return NULL;
    }

    Counter *self = (Counter *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (trig_error(
        asig_counter_init(&self->dsp, asig_server_get_sample_rate(server), asig_server_get_buffer_size( server ), NULL)
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = Counter_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_min)
    {
        PyObject *result = Counter_setMin(self, arg_min);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_max)
    {
        PyObject *result = Counter_setMax(self, arg_max);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_dir)
    {
        PyObject *result = Counter_setDir(self, arg_dir);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = Counter_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = Counter_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    asig_counter_reset(&self->dsp, 0, 1);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Counter_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed control properties. */
/* Python type metadata for Counter_getset. */
static PyGetSetDef Counter_getset[] =
{
    {"input", (getter)Counter_get_input, (setter)Counter_set_input, NULL, NULL},
    {"mul", (getter)Counter_get_mul, (setter)Counter_set_mul, NULL, NULL},
    {"add", (getter)Counter_get_add, (setter)Counter_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for Counter_members. */
static PyMemberDef Counter_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Counter, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Counter, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for Counter_methods. */
static PyMethodDef Counter_methods[] =
{
    {"getServer", (PyCFunction)Counter_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Counter_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Counter_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Counter_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMin", (PyCFunction)Counter_setMin, METH_O, "Sets minimum value."},
    {"setMax", (PyCFunction)Counter_setMax, METH_O, "Sets maximum value."},
    {"setDir", (PyCFunction)Counter_setDir, METH_O, "Sets direction. 0 = forward, 1 = backward, 2 = back and forth"},
    {"reset", (PyCFunction)Counter_reset, METH_O, "Resets the current count of the counter."},
    {"setMul", (PyCFunction)Counter_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Counter_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Counter_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Counter_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for CounterType_slots. */
static PyType_Slot CounterType_slots[] =
{
    {Py_tp_dealloc, Counter_dealloc},
    {Py_tp_doc, "Counter objects. Integer incrementor."},
    {Py_tp_traverse, Counter_traverse},
    {Py_tp_clear, Counter_clear},
    {Py_tp_methods, Counter_methods},
    {Py_tp_members, Counter_members},
    {Py_nb_add, Counter_add},
    {Py_nb_subtract, Counter_sub},
    {Py_nb_multiply, Counter_multiply},
    {Py_nb_true_divide, Counter_div},
    {Py_nb_inplace_add, Counter_inplace_add},
    {Py_nb_inplace_subtract, Counter_inplace_sub},
    {Py_nb_inplace_multiply, Counter_inplace_multiply},
    {Py_nb_inplace_true_divide, Counter_inplace_div},
    {Py_tp_getset, Counter_getset},
    {Py_tp_new, Counter_new},
    {0, NULL}
};

/* Python type metadata for CounterType_spec. */
static PyType_Spec CounterType_spec =
{
    "_pyo.Counter_base",
    sizeof(Counter),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    CounterType_slots
};

PyTypeObject * PyoCreateCounterType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &CounterType_spec, NULL);
}

/***************************************************/
/******* Thresh ***********/
/***************************************************/
/* Python providers and callbacks around concrete native Thresh state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter threshold;
    asig_thresh dsp;
} Thresh;

static void Thresh_compute(Thresh *self)
{
    asig_thresh_process(&self->dsp);
}

static int Thresh_traverse(Thresh *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->threshold.object);
    Py_VISIT(self->threshold.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Thresh_clear(Thresh *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_thresh_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->threshold);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Thresh_dealloc(Thresh *self)
{
    pyo_GC_UNTRACK(self);
    Thresh_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * Thresh_getServer(Thresh *self)
{
    GET_SERVER
}

static PyObject * Thresh_getStream(Thresh *self)
{
    GET_STREAM
}

static PyObject * Thresh_play(Thresh *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * Thresh_stop(Thresh *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * Thresh_setMul(Thresh *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * Thresh_setAdd(Thresh *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Thresh_setSub(Thresh *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Thresh_setDiv(Thresh *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * Thresh_multiply(Thresh *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * Thresh_add(Thresh *self, PyObject *arg)
{
    ADD
}

static PyObject * Thresh_sub(Thresh *self, PyObject *arg)
{
    SUB
}

static PyObject * Thresh_div(Thresh *self, PyObject *arg)
{
    DIV
}

static PyObject * Thresh_inplace_multiply(Thresh *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * Thresh_inplace_add(Thresh *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * Thresh_inplace_sub(Thresh *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * Thresh_inplace_div(Thresh *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * Thresh_get_mul(Thresh *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Thresh_set_mul(Thresh *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Thresh_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Thresh_get_add(Thresh *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Thresh_set_add(Thresh *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Thresh_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Thresh_apply_input(void *object, double value, const asig_stream *source)
{
    trig_error(asig_thresh_set_input(object, value, source));
}

static PyObject * Thresh_setInput(Thresh *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, Thresh_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Thresh_get_input(Thresh *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int Thresh_set_input(Thresh *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = Thresh_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Thresh_apply_threshold(void *object, double value, const asig_stream *source)
{
    trig_error(asig_thresh_set_threshold(object, value, source));
}

static PyObject * Thresh_setThreshold(Thresh *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->threshold, Thresh_apply_threshold, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Thresh_get_threshold(Thresh *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->threshold, self->dsp.threshold);
}

static int Thresh_set_threshold(Thresh *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = Thresh_setThreshold(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Thresh_setDir(Thresh *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred() || (value < 0 || value > 2))
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_ValueError, "Invalid trigger processor configuration.");
        }

        return NULL;
    }

    self->dsp.dir = value;
    Py_RETURN_NONE;
}

static PyObject * Thresh_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_threshold = NULL;
    PyObject *arg_dir = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    static char *keywords[] = {"input", "threshold", "dir", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOO",
        keywords,
        &arg_input,
        &arg_threshold,
        &arg_dir,
        &arg_mul,
        &arg_add
    ))
    {
        return NULL;
    }

    Thresh *self = (Thresh *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (trig_error(
        asig_thresh_init_from_server(&self->dsp, server, NULL)
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = Thresh_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_threshold)
    {
        PyObject *result = Thresh_setThreshold(self, arg_threshold);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_dir)
    {
        PyObject *result = Thresh_setDir(self, arg_dir);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = Thresh_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = Thresh_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Thresh_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed control properties. */
/* Python type metadata for Thresh_getset. */
static PyGetSetDef Thresh_getset[] =
{
    {"input", (getter)Thresh_get_input, (setter)Thresh_set_input, NULL, NULL},
    {"threshold", (getter)Thresh_get_threshold, (setter)Thresh_set_threshold, NULL, NULL},
    {"mul", (getter)Thresh_get_mul, (setter)Thresh_set_mul, NULL, NULL},
    {"add", (getter)Thresh_get_add, (setter)Thresh_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for Thresh_members. */
static PyMemberDef Thresh_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Thresh, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Thresh, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for Thresh_methods. */
static PyMethodDef Thresh_methods[] =
{
    {"getServer", (PyCFunction)Thresh_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Thresh_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Thresh_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Thresh_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setThreshold", (PyCFunction)Thresh_setThreshold, METH_O, "Sets threshold value."},
    {"setDir", (PyCFunction)Thresh_setDir, METH_O, "Sets direction. 0 = upward, 1 = downward, 2 = up and down"},
    {"setMul", (PyCFunction)Thresh_setMul, METH_O, "Sets mul factor."},
    {"setAdd", (PyCFunction)Thresh_setAdd, METH_O, "Sets add factor."},
    {"setSub", (PyCFunction)Thresh_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Thresh_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for ThreshType_slots. */
static PyType_Slot ThreshType_slots[] =
{
    {Py_tp_dealloc, Thresh_dealloc},
    {Py_tp_doc, "Thresh objects. Threshold detector."},
    {Py_tp_traverse, Thresh_traverse},
    {Py_tp_clear, Thresh_clear},
    {Py_tp_methods, Thresh_methods},
    {Py_tp_members, Thresh_members},
    {Py_nb_add, Thresh_add},
    {Py_nb_subtract, Thresh_sub},
    {Py_nb_multiply, Thresh_multiply},
    {Py_nb_true_divide, Thresh_div},
    {Py_nb_inplace_add, Thresh_inplace_add},
    {Py_nb_inplace_subtract, Thresh_inplace_sub},
    {Py_nb_inplace_multiply, Thresh_inplace_multiply},
    {Py_nb_inplace_true_divide, Thresh_inplace_div},
    {Py_tp_getset, Thresh_getset},
    {Py_tp_new, Thresh_new},
    {0, NULL}
};

/* Python type metadata for ThreshType_spec. */
static PyType_Spec ThreshType_spec =
{
    "_pyo.Thresh_base",
    sizeof(Thresh),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    ThreshType_slots
};

PyTypeObject * PyoCreateThreshType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ThreshType_spec, NULL);
}

/***************************************************/
/******* Percent ***********/
/***************************************************/
/* Python providers and callbacks around concrete native Percent state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter percent;
    asig_percent dsp;
} Percent;

static void Percent_compute(Percent *self)
{
    asig_percent_process(&self->dsp);
}

static int Percent_traverse(Percent *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->percent.object);
    Py_VISIT(self->percent.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Percent_clear(Percent *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_percent_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->percent);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Percent_dealloc(Percent *self)
{
    pyo_GC_UNTRACK(self);
    Percent_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * Percent_getServer(Percent *self)
{
    GET_SERVER
}

static PyObject * Percent_getStream(Percent *self)
{
    GET_STREAM
}

static PyObject * Percent_play(Percent *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * Percent_stop(Percent *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * Percent_setMul(Percent *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * Percent_setAdd(Percent *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Percent_setSub(Percent *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Percent_setDiv(Percent *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * Percent_multiply(Percent *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * Percent_add(Percent *self, PyObject *arg)
{
    ADD
}

static PyObject * Percent_sub(Percent *self, PyObject *arg)
{
    SUB
}

static PyObject * Percent_div(Percent *self, PyObject *arg)
{
    DIV
}

static PyObject * Percent_inplace_multiply(Percent *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * Percent_inplace_add(Percent *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * Percent_inplace_sub(Percent *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * Percent_inplace_div(Percent *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * Percent_get_mul(Percent *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Percent_set_mul(Percent *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Percent_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Percent_get_add(Percent *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Percent_set_add(Percent *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Percent_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Percent_apply_input(void *object, double value, const asig_stream *source)
{
    trig_error(asig_percent_set_input(object, value, source));
}

static PyObject * Percent_setInput(Percent *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, Percent_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Percent_get_input(Percent *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int Percent_set_input(Percent *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = Percent_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Percent_apply_percent(void *object, double value, const asig_stream *source)
{
    trig_error(asig_percent_set_percent(object, value, source));
}

static PyObject * Percent_setPercent(Percent *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->percent, Percent_apply_percent, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Percent_get_percent(Percent *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->percent, self->dsp.percent);
}

static int Percent_set_percent(Percent *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = Percent_setPercent(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Percent_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_percent = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    static char *keywords[] = {"input", "percent", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OOO", keywords, &arg_input, &arg_percent, &arg_mul, &arg_add))
    {
        return NULL;
    }

    Percent *self = (Percent *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (trig_error(
        asig_percent_init(&self->dsp, asig_server_get_sample_rate(server), asig_server_get_buffer_size( server ), NULL)
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = Percent_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_percent)
    {
        PyObject *result = Percent_setPercent(self, arg_percent);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = Percent_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = Percent_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        Py_DECREF(self);
        return NULL;
    }

    Server_generateSeed((Server *)self->server, PERCENT_ID);
    asig_percent_set_random_state(&self->dsp, &state->rand_seed);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Percent_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed control properties. */
/* Python type metadata for Percent_getset. */
static PyGetSetDef Percent_getset[] =
{
    {"input", (getter)Percent_get_input, (setter)Percent_set_input, NULL, NULL},
    {"percent", (getter)Percent_get_percent, (setter)Percent_set_percent, NULL, NULL},
    {"mul", (getter)Percent_get_mul, (setter)Percent_set_mul, NULL, NULL},
    {"add", (getter)Percent_get_add, (setter)Percent_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for Percent_members. */
static PyMemberDef Percent_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Percent, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Percent, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for Percent_methods. */
static PyMethodDef Percent_methods[] =
{
    {"getServer", (PyCFunction)Percent_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Percent_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Percent_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Percent_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setPercent", (PyCFunction)Percent_setPercent, METH_O, "Sets percentange value."},
    {"setMul", (PyCFunction)Percent_setMul, METH_O, "Sets mul factor."},
    {"setAdd", (PyCFunction)Percent_setAdd, METH_O, "Sets add factor."},
    {"setSub", (PyCFunction)Percent_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Percent_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for PercentType_slots. */
static PyType_Slot PercentType_slots[] =
{
    {Py_tp_dealloc, Percent_dealloc},
    {
        Py_tp_doc, "Percent objects. Looks for input triggers and sets how much percentage of it to let pass."
    }
    ,
    {Py_tp_traverse, Percent_traverse},
    {Py_tp_clear, Percent_clear},
    {Py_tp_methods, Percent_methods},
    {Py_tp_members, Percent_members},
    {Py_nb_add, Percent_add},
    {Py_nb_subtract, Percent_sub},
    {Py_nb_multiply, Percent_multiply},
    {Py_nb_true_divide, Percent_div},
    {Py_nb_inplace_add, Percent_inplace_add},
    {Py_nb_inplace_subtract, Percent_inplace_sub},
    {Py_nb_inplace_multiply, Percent_inplace_multiply},
    {Py_nb_inplace_true_divide, Percent_inplace_div},
    {Py_tp_getset, Percent_getset},
    {Py_tp_new, Percent_new},
    {0, NULL}
};

/* Python type metadata for PercentType_spec. */
static PyType_Spec PercentType_spec =
{
    "_pyo.Percent_base",
    sizeof(Percent),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    PercentType_slots
};

PyTypeObject * PyoCreatePercentType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &PercentType_spec, NULL);
}

/*************************/
/******* Timer ***********/
/*************************/
/* Python providers and callbacks around concrete native Timer state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter input2;
    asig_timer dsp;
} Timer;

static void Timer_compute(Timer *self)
{
    asig_timer_process(&self->dsp);
}

static int Timer_traverse(Timer *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->input2.object);
    Py_VISIT(self->input2.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Timer_clear(Timer *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_timer_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->input2);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Timer_dealloc(Timer *self)
{
    pyo_GC_UNTRACK(self);
    Timer_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * Timer_getServer(Timer *self)
{
    GET_SERVER
}

static PyObject * Timer_getStream(Timer *self)
{
    GET_STREAM
}

static PyObject * Timer_play(Timer *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * Timer_stop(Timer *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * Timer_setMul(Timer *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * Timer_setAdd(Timer *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Timer_setSub(Timer *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Timer_setDiv(Timer *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * Timer_multiply(Timer *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * Timer_add(Timer *self, PyObject *arg)
{
    ADD
}

static PyObject * Timer_sub(Timer *self, PyObject *arg)
{
    SUB
}

static PyObject * Timer_div(Timer *self, PyObject *arg)
{
    DIV
}

static PyObject * Timer_inplace_multiply(Timer *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * Timer_inplace_add(Timer *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * Timer_inplace_sub(Timer *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * Timer_inplace_div(Timer *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * Timer_get_mul(Timer *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Timer_set_mul(Timer *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Timer_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Timer_get_add(Timer *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Timer_set_add(Timer *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Timer_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Timer_apply_input(void *object, double value, const asig_stream *source)
{
    trig_error(asig_timer_set_input(object, value, source));
}

static PyObject * Timer_setInput(Timer *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, Timer_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Timer_get_input(Timer *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int Timer_set_input(Timer *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = Timer_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Timer_apply_input2(void *object, double value, const asig_stream *source)
{
    trig_error(asig_timer_set_input2(object, value, source));
}

static PyObject * Timer_setInput2(Timer *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input2, Timer_apply_input2, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Timer_get_input2(Timer *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input2, 0);
}

static int Timer_set_input2(Timer *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = Timer_setInput2(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Timer_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_input2 = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    static char *keywords[] = {"input", "input2", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OO|OO", keywords, &arg_input, &arg_input2, &arg_mul, &arg_add))
    {
        return NULL;
    }

    Timer *self = (Timer *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (trig_error(
        asig_timer_init_from_server(&self->dsp, server, NULL)
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = Timer_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_input2)
    {
        PyObject *result = Timer_setInput2(self, arg_input2);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = Timer_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = Timer_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Timer_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed control properties. */
/* Python type metadata for Timer_getset. */
static PyGetSetDef Timer_getset[] =
{
    {"input", (getter)Timer_get_input, (setter)Timer_set_input, NULL, NULL},
    {"input2", (getter)Timer_get_input2, (setter)Timer_set_input2, NULL, NULL},
    {"mul", (getter)Timer_get_mul, (setter)Timer_set_mul, NULL, NULL},
    {"add", (getter)Timer_get_add, (setter)Timer_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for Timer_members. */
static PyMemberDef Timer_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Timer, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Timer, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for Timer_methods. */
static PyMethodDef Timer_methods[] =
{
    {"getServer", (PyCFunction)Timer_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Timer_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Timer_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Timer_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)Timer_setMul, METH_O, "Sets mul factor."},
    {"setAdd", (PyCFunction)Timer_setAdd, METH_O, "Sets add factor."},
    {"setSub", (PyCFunction)Timer_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Timer_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TimerType_slots. */
static PyType_Slot TimerType_slots[] =
{
    {Py_tp_dealloc, Timer_dealloc},
    {Py_tp_doc, "Timer objects. Returns elapsed time between two triggers."},
    {Py_tp_traverse, Timer_traverse},
    {Py_tp_clear, Timer_clear},
    {Py_tp_methods, Timer_methods},
    {Py_tp_members, Timer_members},
    {Py_nb_add, Timer_add},
    {Py_nb_subtract, Timer_sub},
    {Py_nb_multiply, Timer_multiply},
    {Py_nb_true_divide, Timer_div},
    {Py_nb_inplace_add, Timer_inplace_add},
    {Py_nb_inplace_subtract, Timer_inplace_sub},
    {Py_nb_inplace_multiply, Timer_inplace_multiply},
    {Py_nb_inplace_true_divide, Timer_inplace_div},
    {Py_tp_getset, Timer_getset},
    {Py_tp_new, Timer_new},
    {0, NULL}
};

/* Python type metadata for TimerType_spec. */
static PyType_Spec TimerType_spec =
{
    "_pyo.Timer_base",
    sizeof(Timer),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TimerType_slots
};

PyTypeObject * PyoCreateTimerType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TimerType_spec, NULL);
}

/*********************************************************************************************/
/* Iter ********************************************************************************/
/*********************************************************************************************/
/* Python providers and callbacks around concrete native Iter state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    TriggerStream *trig_stream;
    PyObject *choice;
    PyObject *choice_streams;
    PyObject *selected_stream;
    PyObject *selected_provider;
    asig_iter dsp;
} Iter;

static void Iter_compute(Iter *self)
{
    asig_iter_process(&self->dsp);
}

static int Iter_traverse(Iter *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->trig_stream);
    Py_VISIT(self->choice);
    Py_VISIT(self->choice_streams);
    Py_VISIT(self->selected_stream);
    Py_VISIT(self->selected_provider);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Iter_clear(Iter *self)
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

    asig_iter_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->trig_stream);
    Py_CLEAR(self->choice);
    Py_CLEAR(self->choice_streams);
    Py_CLEAR(self->selected_stream);
    Py_CLEAR(self->selected_provider);
    Py_CLEAR(self->server);

    return 0;
}

static void Iter_dealloc(Iter *self)
{
    pyo_GC_UNTRACK(self);
    Iter_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * Iter_getServer(Iter *self)
{
    GET_SERVER
}

static PyObject * Iter_getStream(Iter *self)
{
    GET_STREAM
}

static PyObject * Iter_play(Iter *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * Iter_stop(Iter *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * Iter_out(Iter *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * Iter_setMul(Iter *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * Iter_setAdd(Iter *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Iter_setSub(Iter *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Iter_setDiv(Iter *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * Iter_multiply(Iter *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * Iter_add(Iter *self, PyObject *arg)
{
    ADD
}

static PyObject * Iter_sub(Iter *self, PyObject *arg)
{
    SUB
}

static PyObject * Iter_div(Iter *self, PyObject *arg)
{
    DIV
}

static PyObject * Iter_inplace_multiply(Iter *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * Iter_inplace_add(Iter *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * Iter_inplace_sub(Iter *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * Iter_inplace_div(Iter *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * Iter_get_mul(Iter *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Iter_set_mul(Iter *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Iter_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Iter_get_add(Iter *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Iter_set_add(Iter *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Iter_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Iter_getTriggerStream(Iter *self)
{
    GET_TRIGGER_STREAM
}

static void Iter_apply_input(void *object, double value, const asig_stream *source)
{
    trig_error(asig_iter_set_input(object, value, source));
}

static PyObject * Iter_setInput(Iter *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, Iter_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Iter_get_input(Iter *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int Iter_set_input(Iter *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = Iter_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Iter_setChoice(Iter *self, PyObject *arg)
{
    if (!PyList_Check(arg) || PyList_GET_SIZE(arg) < 1 || PyList_GET_SIZE(arg) > INT_MAX)
    {
        PyErr_SetString(PyExc_ValueError, "Iter requires a nonempty list of scalar/audio choices.");
        return NULL;
    }

    Py_ssize_t count = PyList_GET_SIZE(arg);
    PyObject *snapshot = PyList_GetSlice(arg, 0, count);
    PyObject *streams = PyList_New(count);
    asig_iter_value *values = PyMem_Calloc((size_t)count, sizeof(*values));
    if (!snapshot || !streams || !values)
    {
        Py_XDECREF(snapshot);
        Py_XDECREF(streams);
        PyMem_Free(values);
        return PyErr_NoMemory();
    }

    for (Py_ssize_t i = 0; i < count; i++)
    {
        PyObject *entry = PyList_GET_ITEM(snapshot, i);
        if (PyNumber_Check(entry))
        {
            values[i].value = PyFloat_AsDouble(entry);
            Py_INCREF(Py_None);
            PyList_SET_ITEM(streams, i, Py_None);
        }
        else
        {
            Stream *stream = Asig_GetStream(entry, self->dsp.base.bufsize);
            if (!stream)
            {
                goto error;
            }

            values[i].stream = stream->core;
            PyList_SET_ITEM(streams, i, (PyObject *)stream);
        }

        if (PyErr_Occurred())
        {
            goto error;
        }
    }

    PyObject *selected = NULL;
    PyObject *selected_provider = NULL;
    if (self->dsp.audio_value)
    {
        selected = Py_XNewRef(self->selected_stream);
        selected_provider = Py_XNewRef(self->selected_provider);
        if (self->choice_streams)
        {
            for (Py_ssize_t i = 0; i < PyList_GET_SIZE(self->choice_streams); i++)
            {
                PyObject *stream = PyList_GET_ITEM(self->choice_streams, i);
                if (stream != Py_None && ((Stream *)stream)->core == self->dsp.audio_value)
                {
                    Py_XSETREF(selected, Py_NewRef(stream));
                    Py_XSETREF(selected_provider, Py_NewRef(PyList_GET_ITEM(self->choice, i)));
                    break;
                }
            }
        }
    }

    if (trig_error(asig_iter_set_choice(&self->dsp, values, (size_t)count)) < 0)
    {
        Py_XDECREF(selected);
        Py_XDECREF(selected_provider);
        goto error;
    }

    Py_XSETREF(self->selected_stream, selected);
    Py_XSETREF(self->selected_provider, selected_provider);
    Py_XSETREF(self->choice, snapshot);
    Py_XSETREF(self->choice_streams, streams);
    PyMem_Free(values);
    Py_RETURN_NONE;

error:
    Py_DECREF(snapshot);
    Py_DECREF(streams);
    PyMem_Free(values);

    return NULL;
}

static PyObject * Iter_reset(Iter *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    asig_iter_reset(&self->dsp, value);
    Py_RETURN_NONE;
}

static PyObject * Iter_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_choice = NULL;
    PyObject *arg_init = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    static char *keywords[] = {"input", "choice", "init", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO|OOO",
        keywords,
        &arg_input,
        &arg_choice,
        &arg_init,
        &arg_mul,
        &arg_add
    ))
    {
        return NULL;
    }

    Iter *self = (Iter *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (trig_error(
        asig_iter_init_from_server(&self->dsp, server, NULL)
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = Iter_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_choice)
    {
        PyObject *result = Iter_setChoice(self, arg_choice);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_init)
    {
        MYFLT value = PyFloat_AsDouble(arg_init);
        if (PyErr_Occurred())
        {
            Py_DECREF(self);
            return NULL;
        }

        self->dsp.value = value;
    }

    if (arg_mul)
    {
        PyObject *result = Iter_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = Iter_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    PyTypeObject *trigger_type = PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM);
    self->trig_stream = (TriggerStream *)trigger_type->tp_alloc(trigger_type, 0);
    if (!self->trig_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    TriggerStream_setData(self->trig_stream, self->dsp.trigs_buffer);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Iter_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed control properties. */
/* Python type metadata for Iter_getset. */
static PyGetSetDef Iter_getset[] =
{
    {"input", (getter)Iter_get_input, (setter)Iter_set_input, NULL, NULL},
    {"mul", (getter)Iter_get_mul, (setter)Iter_set_mul, NULL, NULL},
    {"add", (getter)Iter_get_add, (setter)Iter_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for Iter_members. */
static PyMemberDef Iter_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Iter, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Iter, stream), READONLY, "Stream object."},
    {"trig_stream", T_OBJECT_EX, offsetof(Iter, trig_stream), READONLY, "Trigger Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for Iter_methods. */
static PyMethodDef Iter_methods[] =
{
    {"getServer", (PyCFunction)Iter_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Iter_getStream, METH_NOARGS, "Returns stream object."},
    {"_getTriggerStream", (PyCFunction)Iter_getTriggerStream, METH_NOARGS, "Returns trigger stream object."},
    {"play", (PyCFunction)Iter_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Iter_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Iter_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setChoice", (PyCFunction)Iter_setChoice, METH_O, "Sets possible values."},
    {"reset", (PyCFunction)Iter_reset, METH_O, "Resets count to 0."},
    {"setMul", (PyCFunction)Iter_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Iter_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Iter_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Iter_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for IterType_slots. */
static PyType_Slot IterType_slots[] =
{
    {Py_tp_dealloc, Iter_dealloc},
    {Py_tp_doc, "Iter objects. Triggers iterate over a list of values."},
    {Py_tp_traverse, Iter_traverse},
    {Py_tp_clear, Iter_clear},
    {Py_tp_methods, Iter_methods},
    {Py_tp_members, Iter_members},
    {Py_nb_add, Iter_add},
    {Py_nb_subtract, Iter_sub},
    {Py_nb_multiply, Iter_multiply},
    {Py_nb_true_divide, Iter_div},
    {Py_nb_inplace_add, Iter_inplace_add},
    {Py_nb_inplace_subtract, Iter_inplace_sub},
    {Py_nb_inplace_multiply, Iter_inplace_multiply},
    {Py_nb_inplace_true_divide, Iter_inplace_div},
    {Py_tp_getset, Iter_getset},
    {Py_tp_new, Iter_new},
    {0, NULL}
};

/* Python type metadata for IterType_spec. */
static PyType_Spec IterType_spec =
{
    "_pyo.Iter_base",
    sizeof(Iter),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    IterType_slots
};

PyTypeObject * PyoCreateIterType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &IterType_spec, NULL);
}

/*************************/
/******* Count ***********/
/*************************/
/* Python providers and callbacks around concrete native Count state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    asig_count dsp;
} Count;

static void Count_compute(Count *self)
{
    asig_count_process(&self->dsp);
}

static int Count_traverse(Count *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Count_clear(Count *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_count_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Count_dealloc(Count *self)
{
    pyo_GC_UNTRACK(self);
    Count_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * Count_getServer(Count *self)
{
    GET_SERVER
}

static PyObject * Count_getStream(Count *self)
{
    GET_STREAM
}

static PyObject * Count_play(Count *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * Count_stop(Count *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * Count_setMul(Count *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * Count_setAdd(Count *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Count_setSub(Count *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Count_setDiv(Count *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * Count_multiply(Count *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * Count_add(Count *self, PyObject *arg)
{
    ADD
}

static PyObject * Count_sub(Count *self, PyObject *arg)
{
    SUB
}

static PyObject * Count_div(Count *self, PyObject *arg)
{
    DIV
}

static PyObject * Count_inplace_multiply(Count *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * Count_inplace_add(Count *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * Count_inplace_sub(Count *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * Count_inplace_div(Count *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * Count_get_mul(Count *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Count_set_mul(Count *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Count_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Count_get_add(Count *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Count_set_add(Count *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Count_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Count_apply_input(void *object, double value, const asig_stream *source)
{
    trig_error(asig_count_set_input(object, value, source));
}

static PyObject * Count_setInput(Count *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, Count_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Count_get_input(Count *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int Count_set_input(Count *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = Count_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Count_setMin(Count *self, PyObject *arg)
{
    uint64_t value = PyLong_AsUnsignedLongLong(arg);
    if (PyErr_Occurred() || (0))
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_ValueError, "Invalid trigger processor configuration.");
        }

        return NULL;
    }

    if (trig_error(asig_count_set_bounds(&self->dsp, value, self->dsp.max)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject * Count_setMax(Count *self, PyObject *arg)
{
    uint64_t value = arg == Py_None ? 0 : PyLong_AsUnsignedLongLong(arg);
    if (PyErr_Occurred() || (0))
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_ValueError, "Invalid trigger processor configuration.");
        }

        return NULL;
    }

    if (trig_error(asig_count_set_bounds(&self->dsp, self->dsp.min, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject * Count_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_min = NULL;
    PyObject *arg_max = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    static char *keywords[] = {"input", "min", "max", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOO",
        keywords,
        &arg_input,
        &arg_min,
        &arg_max,
        &arg_mul,
        &arg_add
    ))
    {
        return NULL;
    }

    Count *self = (Count *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (trig_error(
        asig_count_init_from_server(&self->dsp, server, NULL)
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = Count_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_min)
    {
        PyObject *result = Count_setMin(self, arg_min);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_max)
    {
        PyObject *result = Count_setMax(self, arg_max);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = Count_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = Count_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Count_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed control properties. */
/* Python type metadata for Count_getset. */
static PyGetSetDef Count_getset[] =
{
    {"input", (getter)Count_get_input, (setter)Count_set_input, NULL, NULL},
    {"mul", (getter)Count_get_mul, (setter)Count_set_mul, NULL, NULL},
    {"add", (getter)Count_get_add, (setter)Count_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for Count_members. */
static PyMemberDef Count_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Count, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Count, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for Count_methods. */
static PyMethodDef Count_methods[] =
{
    {"getServer", (PyCFunction)Count_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Count_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Count_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Count_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMin", (PyCFunction)Count_setMin, METH_O, "Sets the minimum value."},
    {"setMax", (PyCFunction)Count_setMax, METH_O, "Sets the maximum value."},
    {"setMul", (PyCFunction)Count_setMul, METH_O, "Sets mul factor."},
    {"setAdd", (PyCFunction)Count_setAdd, METH_O, "Sets add factor."},
    {"setSub", (PyCFunction)Count_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Count_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for CountType_slots. */
static PyType_Slot CountType_slots[] =
{
    {Py_tp_dealloc, Count_dealloc},
    {Py_tp_doc, "Count objects. Counts integer at audio rate."},
    {Py_tp_traverse, Count_traverse},
    {Py_tp_clear, Count_clear},
    {Py_tp_methods, Count_methods},
    {Py_tp_members, Count_members},
    {Py_nb_add, Count_add},
    {Py_nb_subtract, Count_sub},
    {Py_nb_multiply, Count_multiply},
    {Py_nb_true_divide, Count_div},
    {Py_nb_inplace_add, Count_inplace_add},
    {Py_nb_inplace_subtract, Count_inplace_sub},
    {Py_nb_inplace_multiply, Count_inplace_multiply},
    {Py_nb_inplace_true_divide, Count_inplace_div},
    {Py_tp_getset, Count_getset},
    {Py_tp_new, Count_new},
    {0, NULL}
};

/* Python type metadata for CountType_spec. */
static PyType_Spec CountType_spec =
{
    "_pyo.Count_base",
    sizeof(Count),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    CountType_slots
};

PyTypeObject * PyoCreateCountType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &CountType_spec, NULL);
}

/*************************/
/******* NextTrig ********/
/*************************/
/* Python providers and callbacks around concrete native NextTrig state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter input2;
    asig_next_trig dsp;
} NextTrig;

static void NextTrig_compute(NextTrig *self)
{
    asig_next_trig_process(&self->dsp);
}

static int NextTrig_traverse(NextTrig *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->input2.object);
    Py_VISIT(self->input2.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int NextTrig_clear(NextTrig *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_next_trig_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->input2);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void NextTrig_dealloc(NextTrig *self)
{
    pyo_GC_UNTRACK(self);
    NextTrig_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * NextTrig_getServer(NextTrig *self)
{
    GET_SERVER
}

static PyObject * NextTrig_getStream(NextTrig *self)
{
    GET_STREAM
}

static PyObject * NextTrig_play(NextTrig *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * NextTrig_stop(NextTrig *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * NextTrig_setMul(NextTrig *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * NextTrig_setAdd(NextTrig *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * NextTrig_setSub(NextTrig *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * NextTrig_setDiv(NextTrig *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * NextTrig_multiply(NextTrig *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * NextTrig_add(NextTrig *self, PyObject *arg)
{
    ADD
}

static PyObject * NextTrig_sub(NextTrig *self, PyObject *arg)
{
    SUB
}

static PyObject * NextTrig_div(NextTrig *self, PyObject *arg)
{
    DIV
}

static PyObject * NextTrig_inplace_multiply(NextTrig *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * NextTrig_inplace_add(NextTrig *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * NextTrig_inplace_sub(NextTrig *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * NextTrig_inplace_div(NextTrig *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * NextTrig_get_mul(NextTrig *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int NextTrig_set_mul(NextTrig *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = NextTrig_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * NextTrig_get_add(NextTrig *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int NextTrig_set_add(NextTrig *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = NextTrig_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void NextTrig_apply_input(void *object, double value, const asig_stream *source)
{
    trig_error(asig_next_trig_set_input(object, value, source));
}

static PyObject * NextTrig_setInput(NextTrig *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, NextTrig_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * NextTrig_get_input(NextTrig *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int NextTrig_set_input(NextTrig *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = NextTrig_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void NextTrig_apply_input2(void *object, double value, const asig_stream *source)
{
    trig_error(asig_next_trig_set_input2(object, value, source));
}

static PyObject * NextTrig_setInput2(NextTrig *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input2, NextTrig_apply_input2, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * NextTrig_get_input2(NextTrig *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input2, 0);
}

static int NextTrig_set_input2(NextTrig *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = NextTrig_setInput2(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * NextTrig_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_input2 = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    static char *keywords[] = {"input", "input2", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OO|OO", keywords, &arg_input, &arg_input2, &arg_mul, &arg_add))
    {
        return NULL;
    }

    NextTrig *self = (NextTrig *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (trig_error(
        asig_next_trig_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            asig_server_get_buffer_size( server ),
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = NextTrig_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_input2)
    {
        PyObject *result = NextTrig_setInput2(self, arg_input2);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = NextTrig_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = NextTrig_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(NextTrig_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed control properties. */
/* Python type metadata for NextTrig_getset. */
static PyGetSetDef NextTrig_getset[] =
{
    {"input", (getter)NextTrig_get_input, (setter)NextTrig_set_input, NULL, NULL},
    {"input2", (getter)NextTrig_get_input2, (setter)NextTrig_set_input2, NULL, NULL},
    {"mul", (getter)NextTrig_get_mul, (setter)NextTrig_set_mul, NULL, NULL},
    {"add", (getter)NextTrig_get_add, (setter)NextTrig_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for NextTrig_members. */
static PyMemberDef NextTrig_members[] =
{
    {"server", T_OBJECT_EX, offsetof(NextTrig, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(NextTrig, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for NextTrig_methods. */
static PyMethodDef NextTrig_methods[] =
{
    {"getServer", (PyCFunction)NextTrig_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)NextTrig_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)NextTrig_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)NextTrig_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)NextTrig_setMul, METH_O, "Sets mul factor."},
    {"setAdd", (PyCFunction)NextTrig_setAdd, METH_O, "Sets add factor."},
    {"setSub", (PyCFunction)NextTrig_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)NextTrig_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for NextTrigType_slots. */
static PyType_Slot NextTrigType_slots[] =
{
    {Py_tp_dealloc, NextTrig_dealloc},
    {
        Py_tp_doc, "NextTrig objects. A trig opens a gate only for the next one."
    }
    ,
    {Py_tp_traverse, NextTrig_traverse},
    {Py_tp_clear, NextTrig_clear},
    {Py_tp_methods, NextTrig_methods},
    {Py_tp_members, NextTrig_members},
    {Py_nb_add, NextTrig_add},
    {Py_nb_subtract, NextTrig_sub},
    {Py_nb_multiply, NextTrig_multiply},
    {Py_nb_true_divide, NextTrig_div},
    {Py_nb_inplace_add, NextTrig_inplace_add},
    {Py_nb_inplace_subtract, NextTrig_inplace_sub},
    {Py_nb_inplace_multiply, NextTrig_inplace_multiply},
    {Py_nb_inplace_true_divide, NextTrig_inplace_div},
    {Py_tp_getset, NextTrig_getset},
    {Py_tp_new, NextTrig_new},
    {0, NULL}
};

/* Python type metadata for NextTrigType_spec. */
static PyType_Spec NextTrigType_spec =
{
    "_pyo.NextTrig_base",
    sizeof(NextTrig),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    NextTrigType_slots
};

PyTypeObject * PyoCreateNextTrigType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &NextTrigType_spec, NULL);
}

/* Python providers and callbacks around concrete native TrigVal state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter value;
    asig_trig_val dsp;
} TrigVal;

static void TrigVal_compute(TrigVal *self)
{
    asig_trig_val_process(&self->dsp);
}

static int TrigVal_traverse(TrigVal *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->value.object);
    Py_VISIT(self->value.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int TrigVal_clear(TrigVal *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_trig_val_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->value);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void TrigVal_dealloc(TrigVal *self)
{
    pyo_GC_UNTRACK(self);
    TrigVal_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * TrigVal_getServer(TrigVal *self)
{
    GET_SERVER
}

static PyObject * TrigVal_getStream(TrigVal *self)
{
    GET_STREAM
}

static PyObject * TrigVal_play(TrigVal *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * TrigVal_stop(TrigVal *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * TrigVal_out(TrigVal *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * TrigVal_setMul(TrigVal *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * TrigVal_setAdd(TrigVal *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * TrigVal_setSub(TrigVal *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * TrigVal_setDiv(TrigVal *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * TrigVal_multiply(TrigVal *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * TrigVal_add(TrigVal *self, PyObject *arg)
{
    ADD
}

static PyObject * TrigVal_sub(TrigVal *self, PyObject *arg)
{
    SUB
}

static PyObject * TrigVal_div(TrigVal *self, PyObject *arg)
{
    DIV
}

static PyObject * TrigVal_inplace_multiply(TrigVal *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * TrigVal_inplace_add(TrigVal *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * TrigVal_inplace_sub(TrigVal *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * TrigVal_inplace_div(TrigVal *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * TrigVal_get_mul(TrigVal *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int TrigVal_set_mul(TrigVal *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigVal_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TrigVal_get_add(TrigVal *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int TrigVal_set_add(TrigVal *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigVal_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void TrigVal_apply_input(void *object, double value, const asig_stream *source)
{
    trig_error(asig_trig_val_set_input(object, value, source));
}

static PyObject * TrigVal_setInput(TrigVal *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, TrigVal_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * TrigVal_get_input(TrigVal *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int TrigVal_set_input(TrigVal *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = TrigVal_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void TrigVal_apply_value(void *object, double value, const asig_stream *source)
{
    trig_error(asig_trig_val_set_value(object, value, source));
}

static PyObject * TrigVal_setValue(TrigVal *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->value, TrigVal_apply_value, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * TrigVal_get_value(TrigVal *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->value, self->dsp.value);
}

static int TrigVal_set_value(TrigVal *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger control parameters.");
        return -1;
    }

    PyObject *result = TrigVal_setValue(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TrigVal_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_value = NULL;
    PyObject *arg_init = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    static char *keywords[] = {"input", "value", "init", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOO",
        keywords,
        &arg_input,
        &arg_value,
        &arg_init,
        &arg_mul,
        &arg_add
    ))
    {
        return NULL;
    }

    TrigVal *self = (TrigVal *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (trig_error(
        asig_trig_val_init(&self->dsp, asig_server_get_sample_rate(server), asig_server_get_buffer_size( server ), NULL)
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = TrigVal_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_value)
    {
        PyObject *result = TrigVal_setValue(self, arg_value);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_init)
    {
        MYFLT value = PyFloat_AsDouble(arg_init);
        if (PyErr_Occurred())
        {
            Py_DECREF(self);
            return NULL;
        }

        self->dsp.current_value = value;
    }

    if (arg_mul)
    {
        PyObject *result = TrigVal_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = TrigVal_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TrigVal_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed control properties. */
/* Python type metadata for TrigVal_getset. */
static PyGetSetDef TrigVal_getset[] =
{
    {"input", (getter)TrigVal_get_input, (setter)TrigVal_set_input, NULL, NULL},
    {"value", (getter)TrigVal_get_value, (setter)TrigVal_set_value, NULL, NULL},
    {"mul", (getter)TrigVal_get_mul, (setter)TrigVal_set_mul, NULL, NULL},
    {"add", (getter)TrigVal_get_add, (setter)TrigVal_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for TrigVal_members. */
static PyMemberDef TrigVal_members[] =
{
    {"server", T_OBJECT_EX, offsetof(TrigVal, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(TrigVal, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrigVal_methods. */
static PyMethodDef TrigVal_methods[] =
{
    {"getServer", (PyCFunction)TrigVal_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TrigVal_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)TrigVal_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)TrigVal_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)TrigVal_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setValue", (PyCFunction)TrigVal_setValue, METH_O, "Sets the next value."},
    {"setMul", (PyCFunction)TrigVal_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)TrigVal_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)TrigVal_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)TrigVal_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrigValType_slots. */
static PyType_Slot TrigValType_slots[] =
{
    {Py_tp_dealloc, TrigVal_dealloc},
    {Py_tp_doc, "TrigVal objects. Outputs a previously defined value on a trigger signal."},
    {Py_tp_traverse, TrigVal_traverse},
    {Py_tp_clear, TrigVal_clear},
    {Py_tp_methods, TrigVal_methods},
    {Py_tp_members, TrigVal_members},
    {Py_nb_add, TrigVal_add},
    {Py_nb_subtract, TrigVal_sub},
    {Py_nb_multiply, TrigVal_multiply},
    {Py_nb_true_divide, TrigVal_div},
    {Py_nb_inplace_add, TrigVal_inplace_add},
    {Py_nb_inplace_subtract, TrigVal_inplace_sub},
    {Py_nb_inplace_multiply, TrigVal_inplace_multiply},
    {Py_nb_inplace_true_divide, TrigVal_inplace_div},
    {Py_tp_getset, TrigVal_getset},
    {Py_tp_new, TrigVal_new},
    {0, NULL}
};

/* Python type metadata for TrigValType_spec. */
static PyType_Spec TrigValType_spec =
{
    "_pyo.TrigVal_base",
    sizeof(TrigVal),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TrigValType_slots
};

PyTypeObject * PyoCreateTrigValType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TrigValType_spec, NULL);
}
