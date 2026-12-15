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

/* Python server/arithmetic ownership and concrete native noise generator. */
typedef struct
{
    asig_audio_HEAD
    asig_noise dsp;
} Noise;

static void Noise_compute(Noise *self)
{
    asig_noise_process(&self->dsp);
}

static int Noise_traverse(Noise *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Noise_clear(Noise *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_noise_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Noise_dealloc(Noise *self)
{
    pyo_GC_UNTRACK(self);
    Noise_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Noise_getServer(Noise *self)
{
    GET_SERVER
}

static PyObject *Noise_getStream(Noise *self)
{
    GET_STREAM
}

static PyObject *Noise_play(Noise *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Noise_stop(Noise *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Noise_setMul(Noise *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Noise_setAdd(Noise *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Noise_setDiv(Noise *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Noise_setSub(Noise *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Noise_multiply(Noise *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Noise_add(Noise *self, PyObject *arg)
{
    ADD
}

static PyObject *Noise_sub(Noise *self, PyObject *arg)
{
    SUB
}

static PyObject *Noise_div(Noise *self, PyObject *arg)
{
    DIV
}

static PyObject *Noise_inplace_multiply(Noise *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Noise_inplace_add(Noise *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Noise_inplace_sub(Noise *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Noise_inplace_div(Noise *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Noise_get_mul(Noise *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Noise_set_mul(Noise *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Noise_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Noise_get_add(Noise *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Noise_set_add(Noise *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Noise_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Noise_out(Noise *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Noise_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *mul = NULL, *add = NULL;
    /* Existing generator constructor keyword order. */
    static char *keywords[] = {"mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "|OO", keywords, &mul, &add))
    {
        return NULL;
    }

    Noise *self = (Noise *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_status status = asig_noise_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        NULL,
        0,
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
            PyErr_SetString(PyExc_ValueError, "Invalid noise generator configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Noise_compute));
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
    PyoModuleState *state = PyoState_Get();
    if (!state || Server_generateSeed((Server *)self->server, NOISE_ID) < 0)
    {
        PyErr_SetString(PyExc_RuntimeError, "Cannot initialize noise random state.");
        Py_DECREF(self);

        return NULL;
    }

    asig_noise_set_random_state(&self->dsp, &state->rand_seed);
    asig_noise_set_seed(&self->dsp, asig_random_next(&state->rand_seed));

    return (PyObject *)self;
}

static PyObject *Noise_setType(Noise *self, PyObject *arg)
{
    long type = PyLong_AsLong(arg);
    if (type == -1 && PyErr_Occurred())
    {
        return NULL;
    }

    if (type < 0 || type > 1 || asig_noise_set_type(&self->dsp, (int)type) != ASIG_OK)
    {
        PyErr_SetString(PyExc_ValueError, "Noise type must be zero or one.");

        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Noise_get_type(Noise *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.type);
}

static int Noise_set_type(Noise *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete noise type.");

        return -1;
    }

    PyObject *result = Noise_setType(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed properties and immutable binding identities for Noise. */
static PyGetSetDef Noise_getset[] = {
    {"type", (getter)Noise_get_type, (setter)Noise_set_type, NULL, NULL},
    {"mul", (getter)Noise_get_mul, (setter)Noise_set_mul, NULL, NULL},
    {"add", (getter)Noise_get_add, (setter)Noise_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Noise. */
static PyMemberDef Noise_members[] = {
    {"server", T_OBJECT_EX, offsetof(Noise, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Noise, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Noise. */
static PyMethodDef Noise_methods[] = {
    {"setType", (PyCFunction)Noise_setType, METH_O, "Select uniform or cheap generation without resetting history."},
    {"getServer", (PyCFunction)Noise_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Noise_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Noise_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Noise_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Noise_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Noise_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Noise_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)Noise_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)Noise_setSub, METH_O, "setSub."},
    {NULL}
};

/* Python heap type slots for Noise. */
static PyType_Slot NoiseType_slots[] = {
    {Py_tp_dealloc, Noise_dealloc},
    {Py_tp_doc, "White noise generator."},
    {Py_tp_traverse, Noise_traverse},
    {Py_tp_clear, Noise_clear},
    {Py_tp_methods, Noise_methods},
    {Py_tp_members, Noise_members},
    {Py_tp_getset, Noise_getset},
    {Py_tp_new, Noise_new},
    {Py_nb_multiply, Noise_multiply},
    {Py_nb_add, Noise_add},
    {Py_nb_subtract, Noise_sub},
    {Py_nb_true_divide, Noise_div},
    {Py_nb_inplace_multiply, Noise_inplace_multiply},
    {Py_nb_inplace_add, Noise_inplace_add},
    {Py_nb_inplace_subtract, Noise_inplace_sub},
    {Py_nb_inplace_true_divide, Noise_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Noise. */
static PyType_Spec NoiseType_spec = {
    "_pyo.Noise_base", sizeof(Noise), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, NoiseType_slots
};

PyTypeObject *PyoCreateNoiseType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &NoiseType_spec, NULL);
}
/* Python server/arithmetic ownership and concrete native noise generator. */
typedef struct
{
    asig_audio_HEAD
    asig_pink_noise dsp;
} PinkNoise;

static void PinkNoise_compute(PinkNoise *self)
{
    asig_pink_noise_process(&self->dsp);
}

static int PinkNoise_traverse(PinkNoise *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int PinkNoise_clear(PinkNoise *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_pink_noise_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void PinkNoise_dealloc(PinkNoise *self)
{
    pyo_GC_UNTRACK(self);
    PinkNoise_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *PinkNoise_getServer(PinkNoise *self)
{
    GET_SERVER
}

static PyObject *PinkNoise_getStream(PinkNoise *self)
{
    GET_STREAM
}

static PyObject *PinkNoise_play(PinkNoise *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *PinkNoise_stop(PinkNoise *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *PinkNoise_setMul(PinkNoise *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *PinkNoise_setAdd(PinkNoise *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *PinkNoise_setDiv(PinkNoise *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *PinkNoise_setSub(PinkNoise *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *PinkNoise_multiply(PinkNoise *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *PinkNoise_add(PinkNoise *self, PyObject *arg)
{
    ADD
}

static PyObject *PinkNoise_sub(PinkNoise *self, PyObject *arg)
{
    SUB
}

static PyObject *PinkNoise_div(PinkNoise *self, PyObject *arg)
{
    DIV
}

static PyObject *PinkNoise_inplace_multiply(PinkNoise *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *PinkNoise_inplace_add(PinkNoise *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *PinkNoise_inplace_sub(PinkNoise *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *PinkNoise_inplace_div(PinkNoise *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *PinkNoise_get_mul(PinkNoise *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int PinkNoise_set_mul(PinkNoise *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = PinkNoise_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PinkNoise_get_add(PinkNoise *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int PinkNoise_set_add(PinkNoise *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = PinkNoise_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PinkNoise_out(PinkNoise *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *PinkNoise_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *mul = NULL, *add = NULL;
    /* Existing generator constructor keyword order. */
    static char *keywords[] = {"mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "|OO", keywords, &mul, &add))
    {
        return NULL;
    }

    PinkNoise *self = (PinkNoise *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_status status = asig_pink_noise_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        NULL,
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
            PyErr_SetString(PyExc_ValueError, "Invalid noise generator configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(PinkNoise_compute));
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
    PyoModuleState *state = PyoState_Get();
    if (!state || Server_generateSeed((Server *)self->server, PINKNOISE_ID) < 0)
    {
        PyErr_SetString(PyExc_RuntimeError, "Cannot initialize noise random state.");
        Py_DECREF(self);

        return NULL;
    }

    asig_pink_noise_set_random_state(&self->dsp, &state->rand_seed);

    return (PyObject *)self;
}

/* Native-backed properties and immutable binding identities for PinkNoise. */
static PyGetSetDef PinkNoise_getset[] = {
    {"mul", (getter)PinkNoise_get_mul, (setter)PinkNoise_set_mul, NULL, NULL},
    {"add", (getter)PinkNoise_get_add, (setter)PinkNoise_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for PinkNoise. */
static PyMemberDef PinkNoise_members[] = {
    {"server", T_OBJECT_EX, offsetof(PinkNoise, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(PinkNoise, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for PinkNoise. */
static PyMethodDef PinkNoise_methods[] = {
    {"getServer", (PyCFunction)PinkNoise_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)PinkNoise_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)PinkNoise_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)PinkNoise_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)PinkNoise_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)PinkNoise_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)PinkNoise_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)PinkNoise_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)PinkNoise_setSub, METH_O, "setSub."},
    {NULL}
};

/* Python heap type slots for PinkNoise. */
static PyType_Slot PinkNoiseType_slots[] = {
    {Py_tp_dealloc, PinkNoise_dealloc},
    {Py_tp_doc, "Pink noise generator."},
    {Py_tp_traverse, PinkNoise_traverse},
    {Py_tp_clear, PinkNoise_clear},
    {Py_tp_methods, PinkNoise_methods},
    {Py_tp_members, PinkNoise_members},
    {Py_tp_getset, PinkNoise_getset},
    {Py_tp_new, PinkNoise_new},
    {Py_nb_multiply, PinkNoise_multiply},
    {Py_nb_add, PinkNoise_add},
    {Py_nb_subtract, PinkNoise_sub},
    {Py_nb_true_divide, PinkNoise_div},
    {Py_nb_inplace_multiply, PinkNoise_inplace_multiply},
    {Py_nb_inplace_add, PinkNoise_inplace_add},
    {Py_nb_inplace_subtract, PinkNoise_inplace_sub},
    {Py_nb_inplace_true_divide, PinkNoise_inplace_div},
    {0, NULL}
};

/* Python heap type specification for PinkNoise. */
static PyType_Spec PinkNoiseType_spec = {
    "_pyo.PinkNoise_base", sizeof(PinkNoise), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, PinkNoiseType_slots
};

PyTypeObject *PyoCreatePinkNoiseType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &PinkNoiseType_spec, NULL);
}
/* Python server/arithmetic ownership and concrete native noise generator. */
typedef struct
{
    asig_audio_HEAD
    asig_brown_noise dsp;
} BrownNoise;

static void BrownNoise_compute(BrownNoise *self)
{
    asig_brown_noise_process(&self->dsp);
}

static int BrownNoise_traverse(BrownNoise *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int BrownNoise_clear(BrownNoise *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_brown_noise_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void BrownNoise_dealloc(BrownNoise *self)
{
    pyo_GC_UNTRACK(self);
    BrownNoise_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *BrownNoise_getServer(BrownNoise *self)
{
    GET_SERVER
}

static PyObject *BrownNoise_getStream(BrownNoise *self)
{
    GET_STREAM
}

static PyObject *BrownNoise_play(BrownNoise *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *BrownNoise_stop(BrownNoise *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *BrownNoise_setMul(BrownNoise *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *BrownNoise_setAdd(BrownNoise *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *BrownNoise_setDiv(BrownNoise *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *BrownNoise_setSub(BrownNoise *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *BrownNoise_multiply(BrownNoise *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *BrownNoise_add(BrownNoise *self, PyObject *arg)
{
    ADD
}

static PyObject *BrownNoise_sub(BrownNoise *self, PyObject *arg)
{
    SUB
}

static PyObject *BrownNoise_div(BrownNoise *self, PyObject *arg)
{
    DIV
}

static PyObject *BrownNoise_inplace_multiply(BrownNoise *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *BrownNoise_inplace_add(BrownNoise *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *BrownNoise_inplace_sub(BrownNoise *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *BrownNoise_inplace_div(BrownNoise *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *BrownNoise_get_mul(BrownNoise *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int BrownNoise_set_mul(BrownNoise *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = BrownNoise_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *BrownNoise_get_add(BrownNoise *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int BrownNoise_set_add(BrownNoise *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = BrownNoise_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *BrownNoise_out(BrownNoise *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *BrownNoise_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *mul = NULL, *add = NULL;
    /* Existing generator constructor keyword order. */
    static char *keywords[] = {"mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "|OO", keywords, &mul, &add))
    {
        return NULL;
    }

    BrownNoise *self = (BrownNoise *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_status status = asig_brown_noise_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        NULL,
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
            PyErr_SetString(PyExc_ValueError, "Invalid noise generator configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(BrownNoise_compute));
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
    PyoModuleState *state = PyoState_Get();
    if (!state || Server_generateSeed((Server *)self->server, BROWNNOISE_ID) < 0)
    {
        PyErr_SetString(PyExc_RuntimeError, "Cannot initialize noise random state.");
        Py_DECREF(self);

        return NULL;
    }

    asig_brown_noise_set_random_state(&self->dsp, &state->rand_seed);

    return (PyObject *)self;
}

/* Native-backed properties and immutable binding identities for BrownNoise. */
static PyGetSetDef BrownNoise_getset[] = {
    {"mul", (getter)BrownNoise_get_mul, (setter)BrownNoise_set_mul, NULL, NULL},
    {"add", (getter)BrownNoise_get_add, (setter)BrownNoise_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for BrownNoise. */
static PyMemberDef BrownNoise_members[] = {
    {"server", T_OBJECT_EX, offsetof(BrownNoise, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(BrownNoise, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for BrownNoise. */
static PyMethodDef BrownNoise_methods[] = {
    {"getServer", (PyCFunction)BrownNoise_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)BrownNoise_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)BrownNoise_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)BrownNoise_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)BrownNoise_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)BrownNoise_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)BrownNoise_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)BrownNoise_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)BrownNoise_setSub, METH_O, "setSub."},
    {NULL}
};

/* Python heap type slots for BrownNoise. */
static PyType_Slot BrownNoiseType_slots[] = {
    {Py_tp_dealloc, BrownNoise_dealloc},
    {Py_tp_doc, "Brown noise generator (-6 dB/octave rolloff)."},
    {Py_tp_traverse, BrownNoise_traverse},
    {Py_tp_clear, BrownNoise_clear},
    {Py_tp_methods, BrownNoise_methods},
    {Py_tp_members, BrownNoise_members},
    {Py_tp_getset, BrownNoise_getset},
    {Py_tp_new, BrownNoise_new},
    {Py_nb_multiply, BrownNoise_multiply},
    {Py_nb_add, BrownNoise_add},
    {Py_nb_subtract, BrownNoise_sub},
    {Py_nb_true_divide, BrownNoise_div},
    {Py_nb_inplace_multiply, BrownNoise_inplace_multiply},
    {Py_nb_inplace_add, BrownNoise_inplace_add},
    {Py_nb_inplace_subtract, BrownNoise_inplace_sub},
    {Py_nb_inplace_true_divide, BrownNoise_inplace_div},
    {0, NULL}
};

/* Python heap type specification for BrownNoise. */
static PyType_Spec BrownNoiseType_spec = {
    "_pyo.BrownNoise_base", sizeof(BrownNoise), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, BrownNoiseType_slots
};

PyTypeObject *PyoCreateBrownNoiseType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &BrownNoiseType_spec, NULL);
}
