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

/* Python control/server ownership and concrete native oscillator state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter freq;
    AsigParameter sharp;
    asig_lfo dsp;
} LFO;

static void LFO_compute(LFO *self)
{
    asig_lfo_process(&self->dsp);
}

static int LFO_traverse(LFO *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->sharp.object);
    Py_VISIT(self->sharp.stream);

    return 0;
}

static int LFO_clear(LFO *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_lfo_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->sharp);
    Py_CLEAR(self->server);

    return 0;
}

static void LFO_dealloc(LFO *self)
{
    pyo_GC_UNTRACK(self);
    LFO_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *LFO_getServer(LFO *self)
{
    GET_SERVER
}

static PyObject *LFO_getStream(LFO *self)
{
    GET_STREAM
}

static PyObject *LFO_play(LFO *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *LFO_stop(LFO *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *LFO_setMul(LFO *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *LFO_setAdd(LFO *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *LFO_setDiv(LFO *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *LFO_setSub(LFO *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *LFO_multiply(LFO *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *LFO_add(LFO *self, PyObject *arg)
{
    ADD
}

static PyObject *LFO_sub(LFO *self, PyObject *arg)
{
    SUB
}

static PyObject *LFO_div(LFO *self, PyObject *arg)
{
    DIV
}

static PyObject *LFO_inplace_multiply(LFO *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *LFO_inplace_add(LFO *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *LFO_inplace_sub(LFO *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *LFO_inplace_div(LFO *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *LFO_get_mul(LFO *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int LFO_set_mul(LFO *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = LFO_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *LFO_get_add(LFO *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int LFO_set_add(LFO *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = LFO_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *LFO_out(LFO *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static int lfo_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid LFO configuration, waveform or control stream.");
    }

    return -1;
}

static void LFO_apply_freq(void *object, double value, const asig_stream *source)
{
    lfo_error(asig_lfo_set_freq(object, value, source));
}

static PyObject *LFO_setFreq(LFO *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, LFO_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *LFO_get_freq(LFO *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int LFO_set_freq(LFO *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = LFO_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void LFO_apply_sharp(void *object, double value, const asig_stream *source)
{
    lfo_error(asig_lfo_set_sharp(object, value, source));
}

static PyObject *LFO_setSharp(LFO *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->sharp, LFO_apply_sharp, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *LFO_get_sharp(LFO *self, void *closure)
{
    return Asig_GetParameter(&self->sharp, self->dsp.sharp);
}

static int LFO_set_sharp(LFO *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete sharp.");

        return -1;
    }

    PyObject *result = LFO_setSharp(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *LFO_reset(LFO *self)
{
    asig_lfo_reset(&self->dsp);

    Py_RETURN_NONE;
}

static PyObject *LFO_get_type(LFO *self, void *closure)
{
    return PyLong_FromLong(self->dsp.wavetype);
}

static int LFO_set_type(LFO *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete type.");

        return -1;
    }

    long long waveform = PyLong_AsLongLong(value);
    if (PyErr_Occurred())
    {
        return -1;
    }

    if (waveform < 0 || waveform > 7)
    {
        PyErr_SetString(PyExc_ValueError, "LFO type must be between zero and seven.");

        return -1;
    }

    return lfo_error(asig_lfo_set_type(&self->dsp, (int)waveform));
}

static PyObject *LFO_setType(LFO *self, PyObject *arg)
{
    if (LFO_set_type(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *LFO_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *freq = NULL, *sharp = NULL, *mul = NULL, *add = NULL;
    int waveform = 0;
    /* Existing oscillator constructor keyword order. */
    static char *keywords[] = {"freq", "sharp", "type", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "|OOiOO", keywords, &freq, &sharp, &waveform, &mul, &add))
    {
        return NULL;
    }

    LFO *self = (LFO *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (lfo_error(asig_lfo_init_from_server(&self->dsp, server, waveform, NULL, NULL)) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(LFO_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (sharp)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setSharp", sharp);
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
    if (!state || Server_generateSeed((Server *)self->server, LFO_ID) < 0)
    {
        PyErr_SetString(PyExc_RuntimeError, "Cannot initialize LFO random state.");
        Py_DECREF(self);

        return NULL;
    }

    if (lfo_error(asig_lfo_set_random_state(&self->dsp, &state->rand_seed)) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    return (PyObject *)self;
}

/* Native-backed properties and immutable binding identities for LFO. */
static PyGetSetDef LFO_getset[] = {
    {"freq", (getter)LFO_get_freq, (setter)LFO_set_freq, NULL, NULL},
    {"sharp", (getter)LFO_get_sharp, (setter)LFO_set_sharp, NULL, NULL},
    {"type", (getter)LFO_get_type, (setter)LFO_set_type, NULL, NULL},
    {"mul", (getter)LFO_get_mul, (setter)LFO_set_mul, NULL, NULL},
    {"add", (getter)LFO_get_add, (setter)LFO_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for LFO. */
static PyMemberDef LFO_members[] = {
    {"server", T_OBJECT_EX, offsetof(LFO, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(LFO, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for LFO. */
static PyMethodDef LFO_methods[] = {
    {"setFreq", (PyCFunction)LFO_setFreq, METH_O, "Set frequency in Hz."},
    {"setSharp", (PyCFunction)LFO_setSharp, METH_O, "Set waveform sharpness."},
    {"setType", (PyCFunction)LFO_setType, METH_O, "Select a waveform from zero through seven."},
    {"reset", (PyCFunction)LFO_reset, METH_NOARGS, "Reset phases while retaining held random values."},
    {"getServer", (PyCFunction)LFO_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)LFO_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)LFO_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)LFO_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)LFO_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)LFO_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)LFO_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)LFO_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)LFO_setSub, METH_O, "setSub."},
    {NULL}
};

/* Python heap type slots for LFO. */
static PyType_Slot LFOType_slots[] = {
    {Py_tp_doc, "Eight-waveform oscillator with frequency and sharpness controls."},
    {Py_tp_dealloc, LFO_dealloc},
    {Py_tp_traverse, LFO_traverse},
    {Py_tp_clear, LFO_clear},
    {Py_tp_methods, LFO_methods},
    {Py_tp_members, LFO_members},
    {Py_tp_getset, LFO_getset},
    {Py_tp_new, LFO_new},
    {Py_nb_multiply, LFO_multiply},
    {Py_nb_add, LFO_add},
    {Py_nb_subtract, LFO_sub},
    {Py_nb_true_divide, LFO_div},
    {Py_nb_inplace_multiply, LFO_inplace_multiply},
    {Py_nb_inplace_add, LFO_inplace_add},
    {Py_nb_inplace_subtract, LFO_inplace_sub},
    {Py_nb_inplace_true_divide, LFO_inplace_div},
    {0, NULL}
};

/* Python heap type specification for LFO. */
static PyType_Spec LFOType_spec = {
    "_pyo.LFO_base", sizeof(LFO), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, LFOType_slots
};

PyTypeObject *PyoCreateLFOType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &LFOType_spec, NULL);
}
