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

/* Translate checked native configuration/connection results into Python exceptions. */
static int osc_bank_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid OscBank configuration, table or control stream.");
    }

    return -1;
}

/* Python server/arithmetic ownership and concrete native oscillator bank. */
typedef struct
{
    asig_audio_HEAD
    TableStream *table;
    AsigParameter freq;
    AsigParameter spread;
    AsigParameter slope;
    AsigParameter frndf;
    AsigParameter frnda;
    AsigParameter arndf;
    AsigParameter arnda;
    asig_osc_bank dsp;
} OscBank;

static void OscBank_compute(OscBank *self)
{
    asig_osc_bank_process(&self->dsp);
}

static int OscBank_traverse(OscBank *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->table);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->spread.object);
    Py_VISIT(self->spread.stream);
    Py_VISIT(self->slope.object);
    Py_VISIT(self->slope.stream);
    Py_VISIT(self->frndf.object);
    Py_VISIT(self->frndf.stream);
    Py_VISIT(self->frnda.object);
    Py_VISIT(self->frnda.stream);
    Py_VISIT(self->arndf.object);
    Py_VISIT(self->arndf.stream);
    Py_VISIT(self->arnda.object);
    Py_VISIT(self->arnda.stream);

    return 0;
}

static int OscBank_clear(OscBank *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_osc_bank_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->table);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->spread);
    Asig_ClearParameter(&self->slope);
    Asig_ClearParameter(&self->frndf);
    Asig_ClearParameter(&self->frnda);
    Asig_ClearParameter(&self->arndf);
    Asig_ClearParameter(&self->arnda);
    Py_CLEAR(self->server);

    return 0;
}

static void OscBank_dealloc(OscBank *self)
{
    pyo_GC_UNTRACK(self);
    OscBank_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *OscBank_getServer(OscBank *self)
{
    GET_SERVER
}

static PyObject *OscBank_getStream(OscBank *self)
{
    GET_STREAM
}

static PyObject *OscBank_play(OscBank *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *OscBank_stop(OscBank *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *OscBank_setMul(OscBank *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *OscBank_setAdd(OscBank *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *OscBank_setDiv(OscBank *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *OscBank_setSub(OscBank *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *OscBank_multiply(OscBank *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *OscBank_add(OscBank *self, PyObject *arg)
{
    ADD
}

static PyObject *OscBank_sub(OscBank *self, PyObject *arg)
{
    SUB
}

static PyObject *OscBank_div(OscBank *self, PyObject *arg)
{
    DIV
}

static PyObject *OscBank_inplace_multiply(OscBank *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *OscBank_inplace_add(OscBank *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *OscBank_inplace_sub(OscBank *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *OscBank_inplace_div(OscBank *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *OscBank_get_mul(OscBank *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int OscBank_set_mul(OscBank *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = OscBank_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *OscBank_get_add(OscBank *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int OscBank_set_add(OscBank *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = OscBank_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *OscBank_out(OscBank *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void OscBank_apply_freq(void *object, double value, const asig_stream *source)
{
    osc_bank_error(asig_osc_bank_set_freq(object, value, source));
}

static PyObject *OscBank_setFreq(OscBank *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, OscBank_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *OscBank_get_freq(OscBank *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int OscBank_set_freq(OscBank *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = OscBank_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void OscBank_apply_spread(void *object, double value, const asig_stream *source)
{
    osc_bank_error(asig_osc_bank_set_spread(object, value, source));
}

static PyObject *OscBank_setSpread(OscBank *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->spread, OscBank_apply_spread, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *OscBank_get_spread(OscBank *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->spread, self->dsp.spread);
}

static int OscBank_set_spread(OscBank *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete spread.");

        return -1;
    }

    PyObject *result = OscBank_setSpread(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void OscBank_apply_slope(void *object, double value, const asig_stream *source)
{
    osc_bank_error(asig_osc_bank_set_slope(object, value, source));
}

static PyObject *OscBank_setSlope(OscBank *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->slope, OscBank_apply_slope, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *OscBank_get_slope(OscBank *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->slope, self->dsp.slope);
}

static int OscBank_set_slope(OscBank *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete slope.");

        return -1;
    }

    PyObject *result = OscBank_setSlope(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void OscBank_apply_frndf(void *object, double value, const asig_stream *source)
{
    osc_bank_error(asig_osc_bank_set_frndf(object, value, source));
}

static PyObject *OscBank_setFrndf(OscBank *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->frndf, OscBank_apply_frndf, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *OscBank_get_frndf(OscBank *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->frndf, self->dsp.frndf);
}

static int OscBank_set_frndf(OscBank *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete frndf.");

        return -1;
    }

    PyObject *result = OscBank_setFrndf(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void OscBank_apply_frnda(void *object, double value, const asig_stream *source)
{
    osc_bank_error(asig_osc_bank_set_frnda(object, value, source));
}

static PyObject *OscBank_setFrnda(OscBank *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->frnda, OscBank_apply_frnda, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *OscBank_get_frnda(OscBank *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->frnda, self->dsp.frnda);
}

static int OscBank_set_frnda(OscBank *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete frnda.");

        return -1;
    }

    PyObject *result = OscBank_setFrnda(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void OscBank_apply_arndf(void *object, double value, const asig_stream *source)
{
    osc_bank_error(asig_osc_bank_set_arndf(object, value, source));
}

static PyObject *OscBank_setArndf(OscBank *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->arndf, OscBank_apply_arndf, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *OscBank_get_arndf(OscBank *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->arndf, self->dsp.arndf);
}

static int OscBank_set_arndf(OscBank *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arndf.");

        return -1;
    }

    PyObject *result = OscBank_setArndf(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void OscBank_apply_arnda(void *object, double value, const asig_stream *source)
{
    osc_bank_error(asig_osc_bank_set_arnda(object, value, source));
}

static PyObject *OscBank_setArnda(OscBank *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->arnda, OscBank_apply_arnda, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *OscBank_get_arnda(OscBank *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->arnda, self->dsp.arnda);
}

static int OscBank_set_arnda(OscBank *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arnda.");

        return -1;
    }

    PyObject *result = OscBank_setArnda(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *OscBank_getTable(OscBank *self)
{
    return Py_NewRef(self->table);
}

static PyObject *OscBank_setTable(OscBank *self, PyObject *arg)
{
    TableStream *next = Asig_GetTable(arg);
    if (!next)
    {
        return NULL;
    }

    if (osc_bank_error(asig_osc_bank_set_table(&self->dsp, next->core)) < 0)
    {
        Py_DECREF(next);

        return NULL;
    }

    Py_XSETREF(self->table, next);

    Py_RETURN_NONE;
}

static PyObject *OscBank_get_table(OscBank *self, void *closure)
{
    (void)closure;

    return OscBank_getTable(self);
}

static int OscBank_set_table(OscBank *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete table.");

        return -1;
    }

    PyObject *result = OscBank_setTable(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *OscBank_setFjit(OscBank *self, PyObject *arg)
{
    long fjit = PyLong_AsLong(arg);
    if (fjit == -1 && PyErr_Occurred())
    {
        return NULL;
    }

    if (fjit < INT_MIN || fjit > INT_MAX)
    {
        PyErr_SetString(PyExc_OverflowError, "OscBank jitter setting does not fit an int.");

        return NULL;
    }

    if (osc_bank_error(asig_osc_bank_set_fjit(&self->dsp, (int)fjit)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *OscBank_get_fjit(OscBank *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.fjit);
}

static int OscBank_set_fjit(OscBank *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete fjit.");

        return -1;
    }

    PyObject *result = OscBank_setFjit(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *OscBank_get_num(OscBank *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.stages);
}

static PyObject *OscBank_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *table;
    PyObject *freq = NULL, *spread = NULL, *slope = NULL, *frndf = NULL, *frnda = NULL;
    PyObject *arndf = NULL, *arnda = NULL, *mul = NULL, *add = NULL;
    int stages = 24, fjit = 0;
    /* Existing oscillator bank constructor keyword order. */
    static char *keywords[] = {
        "table", "freq", "spread", "slope", "frndf", "frnda", "arndf", "arnda", "num", "fjit", "mul", "add", NULL
    };
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOOOOOiiOO",
        keywords,
        &table,
        &freq,
        &spread,
        &slope,
        &frndf,
        &frnda,
        &arndf,
        &arnda,
        &stages,
        &fjit,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    OscBank *self = (OscBank *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    self->table = Asig_GetTable(table);
    if (!self->table)
    {
        Py_DECREF(self);

        return NULL;
    }

    if (osc_bank_error(asig_osc_bank_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->table->core,
        stages,
        fjit,
        NULL,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(OscBank_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (spread)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setSpread", spread);
    }

    if (slope)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setSlope", slope);
    }

    if (frndf)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFrndf", frndf);
    }

    if (frnda)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFrnda", frnda);
    }

    if (arndf)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setArndf", arndf);
    }

    if (arnda)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setArnda", arnda);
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
    PyoModuleState *state = PyoState_Get();
    if (!state || Server_generateSeed((Server *)self->server, OSCBANK_ID) < 0)
    {
        PyErr_SetString(PyExc_RuntimeError, "Cannot initialize OscBank random state.");
        Py_DECREF(self);

        return NULL;
    }

    asig_osc_bank_set_random_state(&self->dsp, &state->rand_seed);

    return (PyObject *)self;
}

/* Native-backed properties and immutable binding identities for OscBank. */
static PyGetSetDef OscBank_getset[] = {
    {"freq", (getter)OscBank_get_freq, (setter)OscBank_set_freq, NULL, NULL},
    {"spread", (getter)OscBank_get_spread, (setter)OscBank_set_spread, NULL, NULL},
    {"slope", (getter)OscBank_get_slope, (setter)OscBank_set_slope, NULL, NULL},
    {"frndf", (getter)OscBank_get_frndf, (setter)OscBank_set_frndf, NULL, NULL},
    {"frnda", (getter)OscBank_get_frnda, (setter)OscBank_set_frnda, NULL, NULL},
    {"arndf", (getter)OscBank_get_arndf, (setter)OscBank_set_arndf, NULL, NULL},
    {"arnda", (getter)OscBank_get_arnda, (setter)OscBank_set_arnda, NULL, NULL},
    {"table", (getter)OscBank_get_table, (setter)OscBank_set_table, NULL, NULL},
    {"fjit", (getter)OscBank_get_fjit, (setter)OscBank_set_fjit, NULL, NULL},
    {"num", (getter)OscBank_get_num, NULL, NULL, NULL},
    {"mul", (getter)OscBank_get_mul, (setter)OscBank_set_mul, NULL, NULL},
    {"add", (getter)OscBank_get_add, (setter)OscBank_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for OscBank. */
static PyMemberDef OscBank_members[] = {
    {"server", T_OBJECT_EX, offsetof(OscBank, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(OscBank, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for OscBank. */
static PyMethodDef OscBank_methods[] = {
    {"setFreq", (PyCFunction)OscBank_setFreq, METH_O, "Set freq."},
    {"setSpread", (PyCFunction)OscBank_setSpread, METH_O, "Set spread."},
    {"setSlope", (PyCFunction)OscBank_setSlope, METH_O, "Set slope."},
    {"setFrndf", (PyCFunction)OscBank_setFrndf, METH_O, "Set frndf."},
    {"setFrnda", (PyCFunction)OscBank_setFrnda, METH_O, "Set frnda."},
    {"setArndf", (PyCFunction)OscBank_setArndf, METH_O, "Set arndf."},
    {"setArnda", (PyCFunction)OscBank_setArnda, METH_O, "Set arnda."},
    {"setTable", (PyCFunction)OscBank_setTable, METH_O, "Set table."},
    {"setFjit", (PyCFunction)OscBank_setFjit, METH_O, "Set fjit."},
    {"getTable", (PyCFunction)OscBank_getTable, METH_NOARGS, "Return the waveform table stream."},
    {"getServer", (PyCFunction)OscBank_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)OscBank_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)OscBank_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)OscBank_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)OscBank_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)OscBank_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)OscBank_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)OscBank_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)OscBank_setSub, METH_O, "setSub."},
    {NULL}
};

/* Python heap type slots for OscBank. */
static PyType_Slot OscBankType_slots[] = {
    {Py_tp_dealloc, OscBank_dealloc},
    {Py_tp_doc, "Table oscillator bank with random frequency and amplitude modulation."},
    {Py_tp_traverse, OscBank_traverse},
    {Py_tp_clear, OscBank_clear},
    {Py_tp_methods, OscBank_methods},
    {Py_tp_members, OscBank_members},
    {Py_tp_getset, OscBank_getset},
    {Py_tp_new, OscBank_new},
    {Py_nb_multiply, OscBank_multiply},
    {Py_nb_add, OscBank_add},
    {Py_nb_subtract, OscBank_sub},
    {Py_nb_true_divide, OscBank_div},
    {Py_nb_inplace_multiply, OscBank_inplace_multiply},
    {Py_nb_inplace_add, OscBank_inplace_add},
    {Py_nb_inplace_subtract, OscBank_inplace_sub},
    {Py_nb_inplace_true_divide, OscBank_inplace_div},
    {0, NULL}
};

/* Python heap type specification for OscBank. */
static PyType_Spec OscBankType_spec = {
    "_pyo.OscBank_base", sizeof(OscBank), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, OscBankType_slots
};

PyTypeObject *PyoCreateOscBankType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &OscBankType_spec, NULL);
}
