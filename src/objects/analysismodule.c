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

#include <limits.h>
#include <math.h>

#include "pyomodule.h"
#include "streammodule.h"
#include "servermodule.h"
#include "dummymodule.h"
#include "asigmodule.h"

/* Python lifetime references and owned native follower processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter freq;
    asig_follower dsp;
} Follower;

static void Follower_applyFreq(void *context, double value, const asig_stream *source)
{
    asig_follower *self = context;
    if (source)
    {
        asig_follower_set_freq_stream(self, source);
    }
    else
    {
        asig_follower_set_freq(self, value);
    }
}

static void Follower_compute_next_data_frame(Follower *self)
{
    asig_follower_process(&self->dsp);
}

static int Follower_traverse(Follower *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);

    return 0;
}

static int Follower_clear(Follower *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_follower_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->freq);

    return 0;
}

static void Follower_dealloc(Follower *self)
{
    pyo_GC_UNTRACK(self);
    Follower_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Follower_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *inputtmp;
    PyObject *freqtmp = NULL;
    PyObject *multmp = NULL;
    PyObject *addtmp = NULL;
    Follower *self = (Follower *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Follower_compute_next_data_frame));

    /* Accepted Python constructor arguments in public API order. */
    static char *kwlist[] = {"input", "freq", "mul", "add", NULL};

    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOO",
        kwlist,
        &inputtmp,
        &freqtmp,
        &multmp,
        &addtmp
    ))
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input_stream = Asig_GetStream(inputtmp, asig_server_get_buffer_size(&((Server *)self->server)->dsp));
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    Py_INCREF(inputtmp);
    self->input = inputtmp;
    asig_status status = asig_follower_init_from_server(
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
            PyErr_SetString(PyExc_ValueError, "Unsupported Follower configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freqtmp)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freqtmp);
    }

    if (multmp)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMul", multmp);
    }

    if (addtmp)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAdd", addtmp);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

static PyObject *Follower_getServer(Follower *self)
{
    GET_SERVER
}

static PyObject *Follower_getStream(Follower *self)
{
    GET_STREAM
}

static PyObject *Follower_setMul(Follower *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Follower_setAdd(Follower *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Follower_setSub(Follower *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Follower_setDiv(Follower *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Follower_play(Follower *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Follower_stop(Follower *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Follower_multiply(Follower *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Follower_inplace_multiply(Follower *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Follower_add(Follower *self, PyObject *arg)
{
    ADD
}

static PyObject *Follower_inplace_add(Follower *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Follower_sub(Follower *self, PyObject *arg)
{
    SUB
}

static PyObject *Follower_inplace_sub(Follower *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Follower_div(Follower *self, PyObject *arg)
{
    DIV
}

static PyObject *Follower_inplace_div(Follower *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Follower_setFreq(Follower *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, Follower_applyFreq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Follower_getMulAttribute(Follower *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Follower_setMulAttribute(Follower *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Follower_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Follower_getAddAttribute(Follower *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Follower_setAddAttribute(Follower *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Follower_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Follower_getFreqAttribute(Follower *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int Follower_setFreqAttribute(Follower *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = Follower_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed scalar and source properties. */
static PyGetSetDef Follower_getset[] =
{
    {"mul", (getter)Follower_getMulAttribute, (setter)Follower_setMulAttribute, NULL, NULL},
    {"add", (getter)Follower_getAddAttribute, (setter)Follower_setAddAttribute, NULL, NULL},
    {"freq", (getter)Follower_getFreqAttribute, (setter)Follower_setFreqAttribute, NULL, NULL},
    {NULL}
};

/* Python object interface and type metadata. */
static PyMemberDef Follower_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Follower, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Follower, stream), 0, "Stream object."},
    {"input", T_OBJECT_EX, offsetof(Follower, input), 0, "Input sound object."},
    {NULL}  /* Sentinel */
};

/* Python object interface and type metadata. */
static PyMethodDef Follower_methods[] =
{
    {"getServer", (PyCFunction)Follower_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Follower_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Follower_play, METH_VARARGS | METH_KEYWORDS, "Starts analysis processing."},
    {"stop", (PyCFunction)Follower_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setFreq", (PyCFunction)Follower_setFreq, METH_O, "Sets filter cutoff frequency in cycle per second."},
    {"setMul", (PyCFunction)Follower_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Follower_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Follower_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Follower_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python object interface and type metadata. */
static PyType_Slot FollowerType_slots[] =
{
    {Py_tp_dealloc, Follower_dealloc},
    {Py_tp_doc, "Follower objects. Envelope follower."},
    {Py_tp_traverse, Follower_traverse},
    {Py_tp_clear, Follower_clear},
    {Py_tp_methods, Follower_methods},
    {Py_tp_members, Follower_members},
    {Py_tp_getset, Follower_getset},
    {Py_nb_add, Follower_add},
    {Py_nb_subtract, Follower_sub},
    {Py_nb_multiply, Follower_multiply},
    {Py_nb_true_divide, Follower_div},
    {Py_nb_inplace_add, Follower_inplace_add},
    {Py_nb_inplace_subtract, Follower_inplace_sub},
    {Py_nb_inplace_multiply, Follower_inplace_multiply},
    {Py_nb_inplace_true_divide, Follower_inplace_div},
    {Py_tp_new, Follower_new},
    {0, NULL}
};

/* Python object interface and type metadata. */
static PyType_Spec FollowerType_spec =
{
    "_pyo.Follower_base",
    sizeof(Follower),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    FollowerType_slots
};

PyTypeObject *PyoCreateFollowerType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &FollowerType_spec, NULL);
}

/* Python lifetime references and owned native follower2 processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter risetime;
    AsigParameter falltime;
    asig_follower2 dsp;
} Follower2;

static void Follower2_applyRisetime(void *context, double value, const asig_stream *source)
{
    asig_follower2 *self = context;
    if (source)
    {
        asig_follower2_set_risetime_stream(self, source);
    }
    else
    {
        asig_follower2_set_risetime(self, value);
    }
}

static void Follower2_applyFalltime(void *context, double value, const asig_stream *source)
{
    asig_follower2 *self = context;
    if (source)
    {
        asig_follower2_set_falltime_stream(self, source);
    }
    else
    {
        asig_follower2_set_falltime(self, value);
    }
}

static void Follower2_compute_next_data_frame(Follower2 *self)
{
    asig_follower2_process(&self->dsp);
}

static int Follower2_traverse(Follower2 *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->risetime.object);
    Py_VISIT(self->risetime.stream);
    Py_VISIT(self->falltime.object);
    Py_VISIT(self->falltime.stream);

    return 0;
}

static int Follower2_clear(Follower2 *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_follower2_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->risetime);
    Asig_ClearParameter(&self->falltime);

    return 0;
}

static void Follower2_dealloc(Follower2 *self)
{
    pyo_GC_UNTRACK(self);
    Follower2_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Follower2_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *inputtmp;
    PyObject *risetimetmp = NULL;
    PyObject *falltimetmp = NULL;
    PyObject *multmp = NULL;
    PyObject *addtmp = NULL;
    Follower2 *self = (Follower2 *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Follower2_compute_next_data_frame));

    /* Accepted Python constructor arguments in public API order. */
    static char *kwlist[] = {"input", "risetime", "falltime", "mul", "add", NULL};

    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOO",
        kwlist,
        &inputtmp,
        &risetimetmp,
        &falltimetmp,
        &multmp,
        &addtmp
    ))
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input_stream = Asig_GetStream(inputtmp, asig_server_get_buffer_size(&((Server *)self->server)->dsp));
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    Py_INCREF(inputtmp);
    self->input = inputtmp;
    asig_status status = asig_follower2_init_from_server(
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
            PyErr_SetString(PyExc_ValueError, "Unsupported Follower2 configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (risetimetmp)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setRisetime", risetimetmp);
    }

    if (falltimetmp)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFalltime", falltimetmp);
    }

    if (multmp)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMul", multmp);
    }

    if (addtmp)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAdd", addtmp);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

static PyObject *Follower2_getServer(Follower2 *self)
{
    GET_SERVER
}

static PyObject *Follower2_getStream(Follower2 *self)
{
    GET_STREAM
}

static PyObject *Follower2_setMul(Follower2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Follower2_setAdd(Follower2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Follower2_setSub(Follower2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Follower2_setDiv(Follower2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Follower2_play(Follower2 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Follower2_stop(Follower2 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Follower2_multiply(Follower2 *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Follower2_inplace_multiply(Follower2 *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Follower2_add(Follower2 *self, PyObject *arg)
{
    ADD
}

static PyObject *Follower2_inplace_add(Follower2 *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Follower2_sub(Follower2 *self, PyObject *arg)
{
    SUB
}

static PyObject *Follower2_inplace_sub(Follower2 *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Follower2_div(Follower2 *self, PyObject *arg)
{
    DIV
}

static PyObject *Follower2_inplace_div(Follower2 *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Follower2_setRisetime(Follower2 *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->risetime, Follower2_applyRisetime, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Follower2_setFalltime(Follower2 *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->falltime, Follower2_applyFalltime, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Follower2_getMulAttribute(Follower2 *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Follower2_setMulAttribute(Follower2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Follower2_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Follower2_getAddAttribute(Follower2 *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Follower2_setAddAttribute(Follower2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Follower2_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Follower2_getRisetimeAttribute(Follower2 *self, void *closure)
{
    return Asig_GetParameter(&self->risetime, self->dsp.risetime);
}

static int Follower2_setRisetimeAttribute(Follower2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete risetime.");

        return -1;
    }

    PyObject *result = Follower2_setRisetime(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Follower2_getFalltimeAttribute(Follower2 *self, void *closure)
{
    return Asig_GetParameter(&self->falltime, self->dsp.falltime);
}

static int Follower2_setFalltimeAttribute(Follower2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete falltime.");

        return -1;
    }

    PyObject *result = Follower2_setFalltime(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed scalar and source properties. */
static PyGetSetDef Follower2_getset[] =
{
    {"mul", (getter)Follower2_getMulAttribute, (setter)Follower2_setMulAttribute, NULL, NULL},
    {"add", (getter)Follower2_getAddAttribute, (setter)Follower2_setAddAttribute, NULL, NULL},
    {"risetime", (getter)Follower2_getRisetimeAttribute, (setter)Follower2_setRisetimeAttribute, NULL, NULL},
    {"falltime", (getter)Follower2_getFalltimeAttribute, (setter)Follower2_setFalltimeAttribute, NULL, NULL},
    {NULL}
};

/* Python object interface and type metadata. */
static PyMemberDef Follower2_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Follower2, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Follower2, stream), 0, "Stream object."},
    {"input", T_OBJECT_EX, offsetof(Follower2, input), 0, "Input sound object."},
    {NULL}  /* Sentinel */
};

/* Python object interface and type metadata. */
static PyMethodDef Follower2_methods[] =
{
    {"getServer", (PyCFunction)Follower2_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Follower2_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Follower2_play, METH_VARARGS | METH_KEYWORDS, "Starts analysis processing."},
    {"stop", (PyCFunction)Follower2_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setRisetime", (PyCFunction)Follower2_setRisetime, METH_O, "Sets filter risetime in second."},
    {"setFalltime", (PyCFunction)Follower2_setFalltime, METH_O, "Sets filter falltime in second."},
    {"setMul", (PyCFunction)Follower2_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Follower2_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Follower2_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Follower2_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python object interface and type metadata. */
static PyType_Slot Follower2Type_slots[] =
{
    {Py_tp_dealloc, Follower2_dealloc},
    {Py_tp_doc, "Follower2 objects. Envelope follower."},
    {Py_tp_traverse, Follower2_traverse},
    {Py_tp_clear, Follower2_clear},
    {Py_tp_methods, Follower2_methods},
    {Py_tp_members, Follower2_members},
    {Py_tp_getset, Follower2_getset},
    {Py_nb_add, Follower2_add},
    {Py_nb_subtract, Follower2_sub},
    {Py_nb_multiply, Follower2_multiply},
    {Py_nb_true_divide, Follower2_div},
    {Py_nb_inplace_add, Follower2_inplace_add},
    {Py_nb_inplace_subtract, Follower2_inplace_sub},
    {Py_nb_inplace_multiply, Follower2_inplace_multiply},
    {Py_nb_inplace_true_divide, Follower2_inplace_div},
    {Py_tp_new, Follower2_new},
    {0, NULL}
};

/* Python object interface and type metadata. */
static PyType_Spec Follower2Type_spec =
{
    "_pyo.Follower2_base",
    sizeof(Follower2),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    Follower2Type_slots
};

PyTypeObject *PyoCreateFollower2Type(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &Follower2Type_spec, NULL);
}


/* Python references and the owned native ZCross processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_z_cross dsp;
} ZCross;

static void ZCross_compute_next_data_frame(ZCross *self)
{
    asig_z_cross_process(&self->dsp);
}

static int ZCross_traverse(ZCross *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int ZCross_clear(ZCross *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_z_cross_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);

    return 0;
}

static void ZCross_dealloc(ZCross *self)
{
    pyo_GC_UNTRACK(self);
    ZCross_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *ZCross_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    MYFLT thresh = 0;
    ZCross *self = (ZCross *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(ZCross_compute_next_data_frame));

    /* Public constructor argument order. */
    static char *kwlist[] = {"input", "thresh", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_O_FOO, kwlist, &input, &thresh, &mul, &add))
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
    asig_status status = asig_z_cross_init_from_server(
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
            PyErr_SetString(PyExc_ValueError, "Invalid ZCross configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

    Stream_bindCore(self->stream, asig_z_cross_get_stream(&self->dsp));
    asig_z_cross_set_thresh(&self->dsp, thresh);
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

static PyObject *ZCross_getServer(ZCross *self)
{
    GET_SERVER
}

static PyObject *ZCross_getStream(ZCross *self)
{
    GET_STREAM
}

static PyObject *ZCross_setMul(ZCross *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *ZCross_setAdd(ZCross *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *ZCross_setSub(ZCross *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *ZCross_setDiv(ZCross *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *ZCross_play(ZCross *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *ZCross_stop(ZCross *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *ZCross_multiply(ZCross *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *ZCross_inplace_multiply(ZCross *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *ZCross_add(ZCross *self, PyObject *arg)
{
    ADD
}

static PyObject *ZCross_inplace_add(ZCross *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *ZCross_sub(ZCross *self, PyObject *arg)
{
    SUB
}

static PyObject *ZCross_inplace_sub(ZCross *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *ZCross_div(ZCross *self, PyObject *arg)
{
    DIV
}

static PyObject *ZCross_inplace_div(ZCross *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *ZCross_setThresh(ZCross *self, PyObject *arg)
{
    ASSERT_ARG_NOT_NULL
    if (PyNumber_Check(arg))
    {
        double value = PyFloat_AsDouble(arg);
        if (PyErr_Occurred())
        {
            return NULL;
        }

        asig_z_cross_set_thresh(&self->dsp, value);
    }

    Py_RETURN_NONE;
}

static PyObject *ZCross_getMulAttribute(ZCross *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int ZCross_setMulAttribute(ZCross *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = ZCross_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *ZCross_getAddAttribute(ZCross *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int ZCross_setAddAttribute(ZCross *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = ZCross_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Arithmetic properties backed by native state. */
static PyGetSetDef ZCross_getset[] = {
    {"mul", (getter)ZCross_getMulAttribute, (setter)ZCross_setMulAttribute, NULL, NULL},
    {"add", (getter)ZCross_getAddAttribute, (setter)ZCross_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python PyMemberDef declarations. */
static PyMemberDef ZCross_members[] =
{
    {"server", T_OBJECT_EX, offsetof(ZCross, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(ZCross, stream), 0, "Stream object."},
    {"input", T_OBJECT_EX, offsetof(ZCross, input), 0, "Input sound object."},
    {NULL}  /* Sentinel */
};

/* Python PyMethodDef declarations. */
static PyMethodDef ZCross_methods[] =
{
    {"getServer", (PyCFunction)ZCross_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)ZCross_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)ZCross_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)ZCross_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setThresh", (PyCFunction)ZCross_setThresh, METH_O, "Sets the threshold factor."},
    {"setMul", (PyCFunction)ZCross_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)ZCross_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)ZCross_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)ZCross_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python PyType_Slot declarations. */
static PyType_Slot ZCrossType_slots[] =
{
    {Py_tp_dealloc, ZCross_dealloc},
    {Py_tp_doc, "ZCross objects. Returns number of zero crossing."},
    {Py_tp_traverse, ZCross_traverse},
    {Py_tp_clear, ZCross_clear},
    {Py_tp_methods, ZCross_methods},
    {Py_tp_members, ZCross_members},
    {Py_tp_getset, ZCross_getset},
    {Py_nb_add, ZCross_add},
    {Py_nb_subtract, ZCross_sub},
    {Py_nb_multiply, ZCross_multiply},
    {Py_nb_true_divide, ZCross_div},
    {Py_nb_inplace_add, ZCross_inplace_add},
    {Py_nb_inplace_subtract, ZCross_inplace_sub},
    {Py_nb_inplace_multiply, ZCross_inplace_multiply},
    {Py_nb_inplace_true_divide, ZCross_inplace_div},
    {Py_tp_new, ZCross_new},
    {0, NULL}
};

/* Python PyType_Spec declarations. */
static PyType_Spec ZCrossType_spec =
{
    "_pyo.ZCross_base",
    sizeof(ZCross),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    ZCrossType_slots
};

PyTypeObject *PyoCreateZCrossType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ZCrossType_spec, NULL);
}

/* Python references and the owned native yin analyzer. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_yin dsp;
} Yin;

static void Yin_compute_next_data_frame(Yin *self)
{
    asig_yin_process(&self->dsp);
}

static int Yin_traverse(Yin *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Yin_clear(Yin *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_yin_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);

    return 0;
}

static void Yin_dealloc(Yin *self)
{
    pyo_GC_UNTRACK(self);
    Yin_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Yin_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    int size = 1024;
    double tolerance = .15, minfreq = 40, maxfreq = 1000, cutoff = 1000;
    Yin *self = (Yin *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Yin_compute_next_data_frame));
    /* Public constructor keywords retain their original order. */
    static char *keywords[] = {"input", "tolerance", "minfreq", "maxfreq", "cutoff", "winsize", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|ddddiOO",
        keywords,
        &input,
        &tolerance,
        &minfreq,
        &maxfreq,
        &cutoff,
        &size,
        &mul,
        &add
    ))
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input_stream = Asig_GetStream(input, asig_server_get_buffer_size(&((Server *)self->server)->dsp));
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    Py_INCREF(input);
    self->input = input;

    asig_status status = asig_yin_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        size,
        NULL
    );
    if (status == ASIG_OK &&
        (asig_yin_set_tolerance(&self->dsp, tolerance) != ASIG_OK ||
         asig_yin_set_minfreq(&self->dsp, minfreq) != ASIG_OK ||
         asig_yin_set_maxfreq(&self->dsp, maxfreq) != ASIG_OK ||
         asig_yin_set_cutoff(&self->dsp, cutoff) != ASIG_OK))
    {
        status = ASIG_INVALID_ARGUMENT;
    }

    if (status != ASIG_OK)
    {
        if (status == ASIG_OUT_OF_MEMORY)
        {
            PyErr_NoMemory();
        }
        else
        {
            PyErr_SetString(PyExc_ValueError, "Invalid Yin configuration.");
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

static PyObject *Yin_getServer(Yin *self)
{
    GET_SERVER
}

static PyObject *Yin_getStream(Yin *self)
{
    GET_STREAM
}

static PyObject *Yin_multiply(Yin *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Yin_inplace_multiply(Yin *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Yin_add(Yin *self, PyObject *arg)
{
    ADD
}

static PyObject *Yin_inplace_add(Yin *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Yin_sub(Yin *self, PyObject *arg)
{
    SUB
}

static PyObject *Yin_inplace_sub(Yin *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Yin_div(Yin *self, PyObject *arg)
{
    DIV
}

static PyObject *Yin_inplace_div(Yin *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Yin_setMul(Yin *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Yin_setAdd(Yin *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Yin_setSub(Yin *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Yin_setDiv(Yin *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Yin_play(Yin *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Yin_stop(Yin *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Yin_getMulAttribute(Yin *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Yin_setMulAttribute(Yin *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Yin_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Yin_getAddAttribute(Yin *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Yin_setAddAttribute(Yin *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Yin_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Yin_setTolerance(Yin *self, PyObject *arg)
{
    ASSERT_ARG_NOT_NULL
    if (PyNumber_Check(arg))
    {
        double value = PyFloat_AsDouble(arg);
        if (PyErr_Occurred())
        {
            return NULL;
        }

        if (asig_yin_set_tolerance(&self->dsp, value) != ASIG_OK)
        {
            PyErr_SetString(PyExc_ValueError, "Expected a finite tolerance value.");

            return NULL;
        }
    }

    Py_RETURN_NONE;
}

static PyObject *Yin_setMinfreq(Yin *self, PyObject *arg)
{
    ASSERT_ARG_NOT_NULL
    if (PyNumber_Check(arg))
    {
        double value = PyFloat_AsDouble(arg);
        if (PyErr_Occurred())
        {
            return NULL;
        }

        if (asig_yin_set_minfreq(&self->dsp, value) != ASIG_OK)
        {
            PyErr_SetString(PyExc_ValueError, "Expected a finite minfreq value.");

            return NULL;
        }
    }

    Py_RETURN_NONE;
}

static PyObject *Yin_setMaxfreq(Yin *self, PyObject *arg)
{
    ASSERT_ARG_NOT_NULL
    if (PyNumber_Check(arg))
    {
        double value = PyFloat_AsDouble(arg);
        if (PyErr_Occurred())
        {
            return NULL;
        }

        if (asig_yin_set_maxfreq(&self->dsp, value) != ASIG_OK)
        {
            PyErr_SetString(PyExc_ValueError, "Expected a finite maxfreq value.");

            return NULL;
        }
    }

    Py_RETURN_NONE;
}

static PyObject *Yin_setCutoff(Yin *self, PyObject *arg)
{
    ASSERT_ARG_NOT_NULL
    if (PyNumber_Check(arg))
    {
        double value = PyFloat_AsDouble(arg);
        if (PyErr_Occurred())
        {
            return NULL;
        }

        if (asig_yin_set_cutoff(&self->dsp, value) != ASIG_OK)
        {
            PyErr_SetString(PyExc_ValueError, "Expected a finite cutoff value.");

            return NULL;
        }
    }

    Py_RETURN_NONE;
}

/* Arithmetic properties read native scalar or retained source state. */
static PyGetSetDef Yin_getset[] =
{
    {"mul", (getter)Yin_getMulAttribute, (setter)Yin_setMulAttribute, NULL, NULL},
    {"add", (getter)Yin_getAddAttribute, (setter)Yin_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python-visible references. */
static PyMemberDef Yin_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Yin, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Yin, stream), 0, "Stream object."},
    {"input", T_OBJECT_EX, offsetof(Yin, input), 0, "Input sound object."},
    {NULL}  /* Sentinel */
};

/* Public analysis methods. */
static PyMethodDef Yin_methods[] =
{
    {"getServer", (PyCFunction)Yin_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Yin_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Yin_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Yin_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setTolerance", (PyCFunction)Yin_setTolerance, METH_O, "Sets the tolerance factor."},
    {"setMinfreq", (PyCFunction)Yin_setMinfreq, METH_O, "Sets the minimum frequency in output."},
    {"setMaxfreq", (PyCFunction)Yin_setMaxfreq, METH_O, "Sets the maximum frequency in output."},
    {"setCutoff", (PyCFunction)Yin_setCutoff, METH_O, "Sets the input lowpass filter cutoff frequency."},
    {"setMul", (PyCFunction)Yin_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Yin_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Yin_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Yin_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle and arithmetic slots. */
static PyType_Slot YinType_slots[] =
{
    {Py_tp_dealloc, Yin_dealloc},
    {Py_tp_doc, "Yin objects. Pitch tracker using the Yin algorithm."},
    {Py_tp_traverse, Yin_traverse},
    {Py_tp_clear, Yin_clear},
    {Py_tp_methods, Yin_methods},
    {Py_tp_members, Yin_members},
    {Py_tp_getset, Yin_getset},
    {Py_nb_add, Yin_add},
    {Py_nb_subtract, Yin_sub},
    {Py_nb_multiply, Yin_multiply},
    {Py_nb_true_divide, Yin_div},
    {Py_nb_inplace_add, Yin_inplace_add},
    {Py_nb_inplace_subtract, Yin_inplace_sub},
    {Py_nb_inplace_multiply, Yin_inplace_multiply},
    {Py_nb_inplace_true_divide, Yin_inplace_div},
    {Py_tp_new, Yin_new},
    {0, NULL}
};

/* Module-local type specification. */
static PyType_Spec YinType_spec =
{
    "_pyo.Yin_base",
    sizeof(Yin),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    YinType_slots
};

PyTypeObject *PyoCreateYinType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &YinType_spec, NULL);
}

/* Python references and the owned native centroid analyzer. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_centroid dsp;
} Centroid;

static void Centroid_compute_next_data_frame(Centroid *self)
{
    asig_centroid_process(&self->dsp);
}

static int Centroid_traverse(Centroid *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Centroid_clear(Centroid *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_centroid_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);

    return 0;
}

static void Centroid_dealloc(Centroid *self)
{
    pyo_GC_UNTRACK(self);
    Centroid_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Centroid_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    int size = 1024;
    Centroid *self = (Centroid *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Centroid_compute_next_data_frame));
    /* Public constructor keywords retain their original order. */
    static char *keywords[] = {"input", "size", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|iOO", keywords, &input, &size, &mul, &add))
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input_stream = Asig_GetStream(input, asig_server_get_buffer_size(&((Server *)self->server)->dsp));
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    Py_INCREF(input);
    self->input = input;
    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    if (size < frames)
    {
        PySys_WriteStdout(
            "Warning : Centroid size less than buffer size!\nCentroid size set to buffersize: %d\n",
            frames
        );
    }

    asig_status status = asig_centroid_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        size,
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
            PyErr_SetString(PyExc_ValueError, "Invalid Centroid configuration.");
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

static PyObject *Centroid_getServer(Centroid *self)
{
    GET_SERVER
}

static PyObject *Centroid_getStream(Centroid *self)
{
    GET_STREAM
}

static PyObject *Centroid_multiply(Centroid *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Centroid_inplace_multiply(Centroid *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Centroid_add(Centroid *self, PyObject *arg)
{
    ADD
}

static PyObject *Centroid_inplace_add(Centroid *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Centroid_sub(Centroid *self, PyObject *arg)
{
    SUB
}

static PyObject *Centroid_inplace_sub(Centroid *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Centroid_div(Centroid *self, PyObject *arg)
{
    DIV
}

static PyObject *Centroid_inplace_div(Centroid *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Centroid_setMul(Centroid *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Centroid_setAdd(Centroid *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Centroid_setSub(Centroid *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Centroid_setDiv(Centroid *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Centroid_play(Centroid *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Centroid_stop(Centroid *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Centroid_getMulAttribute(Centroid *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Centroid_setMulAttribute(Centroid *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Centroid_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Centroid_getAddAttribute(Centroid *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Centroid_setAddAttribute(Centroid *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Centroid_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Arithmetic properties read native scalar or retained source state. */
static PyGetSetDef Centroid_getset[] =
{
    {"mul", (getter)Centroid_getMulAttribute, (setter)Centroid_setMulAttribute, NULL, NULL},
    {"add", (getter)Centroid_getAddAttribute, (setter)Centroid_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python-visible references. */
static PyMemberDef Centroid_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Centroid, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Centroid, stream), 0, "Stream object."},
    {"input", T_OBJECT_EX, offsetof(Centroid, input), 0, "Input sound object."},
    {NULL}  /* Sentinel */
};

/* Public analysis methods. */
static PyMethodDef Centroid_methods[] =
{
    {"getServer", (PyCFunction)Centroid_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Centroid_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Centroid_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Centroid_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)Centroid_setMul, METH_O, "Sets Centroid mul factor."},
    {"setAdd", (PyCFunction)Centroid_setAdd, METH_O, "Sets Centroid add factor."},
    {"setSub", (PyCFunction)Centroid_setSub, METH_O, "Sets Centroid add factor."},
    {"setDiv", (PyCFunction)Centroid_setDiv, METH_O, "Sets Centroid mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle and arithmetic slots. */
static PyType_Slot CentroidType_slots[] =
{
    {Py_tp_dealloc, Centroid_dealloc},
    {Py_tp_doc, "Centroid objects. FFT transform."},
    {Py_tp_traverse, Centroid_traverse},
    {Py_tp_clear, Centroid_clear},
    {Py_tp_methods, Centroid_methods},
    {Py_tp_members, Centroid_members},
    {Py_tp_getset, Centroid_getset},
    {Py_nb_add, Centroid_add},
    {Py_nb_subtract, Centroid_sub},
    {Py_nb_multiply, Centroid_multiply},
    {Py_nb_true_divide, Centroid_div},
    {Py_nb_inplace_add, Centroid_inplace_add},
    {Py_nb_inplace_subtract, Centroid_inplace_sub},
    {Py_nb_inplace_multiply, Centroid_inplace_multiply},
    {Py_nb_inplace_true_divide, Centroid_inplace_div},
    {Py_tp_new, Centroid_new},
    {0, NULL}
};

/* Module-local type specification. */
static PyType_Spec CentroidType_spec =
{
    "_pyo.Centroid_base",
    sizeof(Centroid),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    CentroidType_slots
};

PyTypeObject *PyoCreateCentroidType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &CentroidType_spec, NULL);
}

/* Python lifetime references and the native attack detector. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_attack_detector dsp;
} AttackDetector;

static void AttackDetector_compute_next_data_frame(AttackDetector *self)
{
    asig_attack_detector_process(&self->dsp);
}

static int AttackDetector_traverse(AttackDetector *self, visitproc visit, void *arg)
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

static int AttackDetector_clear(AttackDetector *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_attack_detector_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);

    return 0;
}

static void AttackDetector_dealloc(AttackDetector *self)
{
    pyo_GC_UNTRACK(self);
    AttackDetector_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *AttackDetector_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    MYFLT deltime = 0.005, cutoff = 10, maxthresh = 3, minthresh = -30, reltime = 0.1;
    /* Constructor keyword order preserves the established Python API. */
    static char *kwlist[] = {"input", "deltime", "cutoff", "maxthresh", "minthresh", "reltime", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        TYPE_O_FFFFFOO,
        kwlist,
        &input,
        &deltime,
        &cutoff,
        &maxthresh,
        &minthresh,
        &reltime,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    AttackDetector *self = (AttackDetector *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(AttackDetector_compute_next_data_frame));
    self->input_stream = Asig_GetStream(input, asig_server_get_buffer_size(&((Server *)self->server)->dsp));
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    Py_INCREF(input);
    self->input = input;
    asig_status status = asig_attack_detector_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        NULL
    );
    if (status == ASIG_OK)
    {
        status = asig_attack_detector_set_deltime(&self->dsp, deltime);
    }

    if (status == ASIG_OK)
    {
        status = asig_attack_detector_set_cutoff(&self->dsp, cutoff);
    }

    if (status == ASIG_OK)
    {
        status = asig_attack_detector_set_maxthresh(&self->dsp, maxthresh);
    }

    if (status == ASIG_OK)
    {
        status = asig_attack_detector_set_minthresh(&self->dsp, minthresh);
    }

    if (status == ASIG_OK)
    {
        status = asig_attack_detector_set_reltime(&self->dsp, reltime);
    }

    if (status != ASIG_OK)
    {
        if (status == ASIG_OUT_OF_MEMORY)
        {
            PyErr_NoMemory();
        }
        else
        {
            PyErr_SetString(PyExc_ValueError, "Invalid AttackDetector configuration.");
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

static PyObject *AttackDetector_getServer(AttackDetector *self)
{
    GET_SERVER
}

static PyObject *AttackDetector_getStream(AttackDetector *self)
{
    GET_STREAM
}

static PyObject *AttackDetector_setMul(AttackDetector *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *AttackDetector_setAdd(AttackDetector *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *AttackDetector_setSub(AttackDetector *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *AttackDetector_setDiv(AttackDetector *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *AttackDetector_multiply(AttackDetector *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *AttackDetector_inplace_multiply(AttackDetector *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *AttackDetector_add(AttackDetector *self, PyObject *arg)
{
    ADD
}

static PyObject *AttackDetector_inplace_add(AttackDetector *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *AttackDetector_sub(AttackDetector *self, PyObject *arg)
{
    SUB
}

static PyObject *AttackDetector_inplace_sub(AttackDetector *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *AttackDetector_div(AttackDetector *self, PyObject *arg)
{
    DIV
}

static PyObject *AttackDetector_inplace_div(AttackDetector *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *AttackDetector_play(AttackDetector *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *AttackDetector_stop(AttackDetector *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *AttackDetector_setDeltime(AttackDetector *self, PyObject *arg)
{
    ASSERT_ARG_NOT_NULL
    if (PyNumber_Check(arg))
    {
        double value = PyFloat_AsDouble(arg);
        if (PyErr_Occurred())
        {
            return NULL;
        }

        if (asig_attack_detector_set_deltime(&self->dsp, value) != ASIG_OK)
        {
            PyErr_SetString(PyExc_ValueError, "Invalid deltime value.");

            return NULL;
        }
    }

    Py_RETURN_NONE;
}

static PyObject *AttackDetector_setCutoff(AttackDetector *self, PyObject *arg)
{
    ASSERT_ARG_NOT_NULL
    if (PyNumber_Check(arg))
    {
        double value = PyFloat_AsDouble(arg);
        if (PyErr_Occurred())
        {
            return NULL;
        }

        if (asig_attack_detector_set_cutoff(&self->dsp, value) != ASIG_OK)
        {
            PyErr_SetString(PyExc_ValueError, "Invalid cutoff value.");

            return NULL;
        }
    }

    Py_RETURN_NONE;
}

static PyObject *AttackDetector_setMaxthresh(AttackDetector *self, PyObject *arg)
{
    ASSERT_ARG_NOT_NULL
    if (PyNumber_Check(arg))
    {
        double value = PyFloat_AsDouble(arg);
        if (PyErr_Occurred())
        {
            return NULL;
        }

        if (asig_attack_detector_set_maxthresh(&self->dsp, value) != ASIG_OK)
        {
            PyErr_SetString(PyExc_ValueError, "Invalid maxthresh value.");

            return NULL;
        }
    }

    Py_RETURN_NONE;
}

static PyObject *AttackDetector_setMinthresh(AttackDetector *self, PyObject *arg)
{
    ASSERT_ARG_NOT_NULL
    if (PyNumber_Check(arg))
    {
        double value = PyFloat_AsDouble(arg);
        if (PyErr_Occurred())
        {
            return NULL;
        }

        if (asig_attack_detector_set_minthresh(&self->dsp, value) != ASIG_OK)
        {
            PyErr_SetString(PyExc_ValueError, "Invalid minthresh value.");

            return NULL;
        }
    }

    Py_RETURN_NONE;
}

static PyObject *AttackDetector_setReltime(AttackDetector *self, PyObject *arg)
{
    ASSERT_ARG_NOT_NULL
    if (PyNumber_Check(arg))
    {
        double value = PyFloat_AsDouble(arg);
        if (PyErr_Occurred())
        {
            return NULL;
        }

        if (asig_attack_detector_set_reltime(&self->dsp, value) != ASIG_OK)
        {
            PyErr_SetString(PyExc_ValueError, "Invalid reltime value.");

            return NULL;
        }
    }

    Py_RETURN_NONE;
}

static PyObject *AttackDetector_readyToDetect(AttackDetector *self)
{
    asig_attack_detector_ready(&self->dsp);

    Py_RETURN_NONE;
}

static PyObject *AttackDetector_getMulAttribute(AttackDetector *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int AttackDetector_setMulAttribute(AttackDetector *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = AttackDetector_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *AttackDetector_getAddAttribute(AttackDetector *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int AttackDetector_setAddAttribute(AttackDetector *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = AttackDetector_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Python arithmetic properties backed by native state. */
static PyGetSetDef AttackDetector_getset[] = {
    {"mul", (getter)AttackDetector_getMulAttribute, (setter)AttackDetector_setMulAttribute, NULL, NULL},
    {"add", (getter)AttackDetector_getAddAttribute, (setter)AttackDetector_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python-visible binding references. */
static PyMemberDef AttackDetector_members[] =
{
    {"server", T_OBJECT_EX, offsetof(AttackDetector, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(AttackDetector, stream), 0, "Stream object."},
    {"input", T_OBJECT_EX, offsetof(AttackDetector, input), 0, "Input sound object."},
    {NULL}  /* Sentinel */
};

/* Public Python methods. */
static PyMethodDef AttackDetector_methods[] =
{
    {"getServer", (PyCFunction)AttackDetector_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)AttackDetector_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)AttackDetector_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)AttackDetector_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setDeltime", (PyCFunction)AttackDetector_setDeltime, METH_O, "Sets the delay time between current and previous analysis."},
    {"setCutoff", (PyCFunction)AttackDetector_setCutoff, METH_O, "Sets the frequency of the internal lowpass filter."},
    {"setMaxthresh", (PyCFunction)AttackDetector_setMaxthresh, METH_O, "Sets the higher threshold."},
    {"setMinthresh", (PyCFunction)AttackDetector_setMinthresh, METH_O, "Sets the lower threshold."},
    {"setReltime", (PyCFunction)AttackDetector_setReltime, METH_O, "Sets the release time (min time between two detected attacks)."},
    {"readyToDetect", (PyCFunction)AttackDetector_readyToDetect, METH_NOARGS, "Initializes thresholds."},
    {"setMul", (PyCFunction)AttackDetector_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)AttackDetector_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)AttackDetector_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)AttackDetector_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python type lifecycle and arithmetic slots. */
static PyType_Slot AttackDetectorType_slots[] =
{
    {Py_tp_dealloc, AttackDetector_dealloc},
    {Py_tp_doc, "AttackDetector objects. Audio signal peak detection."},
    {Py_tp_traverse, AttackDetector_traverse},
    {Py_tp_clear, AttackDetector_clear},
    {Py_tp_methods, AttackDetector_methods},
    {Py_tp_members, AttackDetector_members},
    {Py_tp_getset, AttackDetector_getset},
    {Py_nb_add, AttackDetector_add},
    {Py_nb_subtract, AttackDetector_sub},
    {Py_nb_multiply, AttackDetector_multiply},
    {Py_nb_true_divide, AttackDetector_div},
    {Py_nb_inplace_add, AttackDetector_inplace_add},
    {Py_nb_inplace_subtract, AttackDetector_inplace_sub},
    {Py_nb_inplace_multiply, AttackDetector_inplace_multiply},
    {Py_nb_inplace_true_divide, AttackDetector_inplace_div},
    {Py_tp_new, AttackDetector_new},
    {0, NULL}
};

/* Public Python type specification. */
static PyType_Spec AttackDetectorType_spec =
{
    "_pyo.AttackDetector_base",
    sizeof(AttackDetector),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    AttackDetectorType_slots
};

PyTypeObject *PyoCreateAttackDetectorType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &AttackDetectorType_spec, NULL);
}


/* Pyo-only waveform display state using the shared asig object and Python stream bridge. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PyObject *input;
    Stream *input_stream;
    PyObject *func;
    asig_object dsp;
    int size;
    int new_size;
    int capacity;
    int width;
    int height;
    int pointer;
    int poll;
    MYFLT gain;
    MYFLT *buffer;
} Scope;

static int Scope_window_size(Scope *self, MYFLT length, int *size)
{
    if (!isfinite(length) || length <= 0)
    {
        PyErr_SetString(PyExc_ValueError, "Scope length must be finite and positive.");

        return -1;
    }

    double samples = length * self->dsp.sr;
    if (samples >= self->capacity + (double)self->dsp.bufsize)
    {
        *size = self->capacity;
    }
    else
    {
        int64_t target = (int64_t)samples;
        int64_t rounded = self->dsp.bufsize;
        if (target > self->dsp.bufsize)
        {
            rounded = ((target - 1) / self->dsp.bufsize) * self->dsp.bufsize;
        }

        *size = rounded > self->capacity ? self->capacity : (int)rounded;
    }

    return 0;
}

static void Scope_compute_next_data_frame(Scope *self)
{
    const MYFLT *input = Stream_getData(self->input_stream);
    for (int i = 0; i < self->dsp.bufsize; ++i)
    {
        if (self->pointer >= self->size)
        {
            if (self->func != Py_None && self->poll)
            {
                PyObject *result = PyObject_CallNoArgs(self->func);
                if (!result)
                {
                    PyErr_Print();
                }
                else
                {
                    Py_DECREF(result);
                }
            }

            self->pointer = 0;
            self->size = self->new_size;
        }

        self->buffer[self->pointer] = input[i];
        ++self->pointer;
    }
}

static PyObject *Scope_display(Scope *self)
{
    MYFLT step = self->size / (MYFLT)self->width;
    MYFLT half_height = self->height * 0.5;
    PyObject *points = PyList_New(self->width);
    if (!points)
    {
        return NULL;
    }

    for (int i = 0; i < self->width; ++i)
    {
        MYFLT pos = i * step;
        MYFLT magnitude;
        if (pos >= self->size - 1)
        {
            magnitude = self->buffer[self->size - 1];
        }
        else
        {
            int index = (int)pos;
            magnitude = self->buffer[index] + (self->buffer[index + 1] - self->buffer[index]) * (pos - index);
        }

        magnitude = magnitude * self->gain * half_height + half_height;
        PyObject *point = Py_BuildValue("(ii)", i, self->height - (int)magnitude);
        if (!point)
        {
            Py_DECREF(points);

            return NULL;
        }

        PyList_SET_ITEM(points, i, point);
    }

    return points;
}

static int Scope_traverse(Scope *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->func);

    return 0;
}

static int Scope_clear(Scope *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_object_destroy(&self->dsp);
    PyMem_RawFree(self->buffer);
    self->buffer = NULL;
    Py_CLEAR(self->server);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Py_CLEAR(self->func);

    return 0;
}

static void Scope_dealloc(Scope *self)
{
    pyo_GC_UNTRACK(self);
    Scope_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Scope_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    MYFLT length = 0.05;
    PyObject *input;
    Scope *self = (Scope *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    self->gain = 1;
    self->width = 500;
    self->height = 400;
    self->poll = 1;
    self->func = Py_NewRef(Py_None);
    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Scope_compute_next_data_frame));

    /* Public constructor argument order. */
    static char *keywords[] = {"input", "length", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_O_F, keywords, &input, &length))
    {
        Py_DECREF(self);

        return NULL;
    }

    const asig_server *server = &((Server *)self->server)->dsp;
    double sample_rate = asig_server_get_sample_rate(server);
    int frames = asig_server_get_buffer_size(server);
    if (!isfinite(sample_rate) || sample_rate < 1 || sample_rate >= INT_MAX || frames <= 0)
    {
        PyErr_SetString(PyExc_ValueError, "Unsupported Scope configuration.");
        Py_DECREF(self);

        return NULL;
    }

    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_object_init(&self->dsp, sample_rate, frames, NULL, NULL, NULL);
    if (status != ASIG_OK)
    {
        if (status == ASIG_OUT_OF_MEMORY)
        {
            PyErr_NoMemory();
        }
        else
        {
            PyErr_SetString(PyExc_ValueError, "Unsupported Scope configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

    Stream_bindCore(self->stream, &self->dsp.stream);
    self->capacity = (int)sample_rate;
    if (self->capacity < frames)
    {
        self->capacity = frames;
    }

    if ((size_t)self->capacity > SIZE_MAX / sizeof(*self->buffer))
    {
        PyErr_NoMemory();
        Py_DECREF(self);

        return NULL;
    }

    if (Scope_window_size(self, length, &self->size) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->new_size = self->size;
    self->buffer = PyMem_RawCalloc((size_t)self->capacity, sizeof(*self->buffer));
    if (!self->buffer)
    {
        PyErr_NoMemory();
        Py_DECREF(self);

        return NULL;
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

static PyObject *Scope_getServer(Scope *self)
{
    GET_SERVER
}

static PyObject *Scope_getStream(Scope *self)
{
    GET_STREAM
}

static PyObject *Scope_play(Scope *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp, args, kwds, 0);
}

static PyObject *Scope_stop(Scope *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp, args, kwds);
}

static PyObject *Scope_setLength(Scope *self, PyObject *arg)
{
    if (PyNumber_Check(arg))
    {
        MYFLT length = PyFloat_AsDouble(arg);
        if (PyErr_Occurred() || Scope_window_size(self, length, &self->new_size) < 0)
        {
            return NULL;
        }
    }

    Py_RETURN_NONE;
}

static PyObject *Scope_setGain(Scope *self, PyObject *arg)
{
    if (PyNumber_Check(arg))
    {
        MYFLT gain = PyFloat_AsDouble(arg);
        if (PyErr_Occurred())
        {
            return NULL;
        }

        if (!isfinite(gain))
        {
            PyErr_SetString(PyExc_ValueError, "Scope gain must be finite.");

            return NULL;
        }

        self->gain = gain;
    }

    Py_RETURN_NONE;
}

static PyObject *Scope_setWidth(Scope *self, PyObject *arg)
{
    if (PyLong_Check(arg))
    {
        long width = PyLong_AsLong(arg);
        if (PyErr_Occurred())
        {
            return NULL;
        }

        if (width < 0 || width > INT_MAX)
        {
            PyErr_SetString(PyExc_ValueError, "Scope width must be a nonnegative C integer.");

            return NULL;
        }

        self->width = (int)width;
    }

    Py_RETURN_NONE;
}

static PyObject *Scope_setHeight(Scope *self, PyObject *arg)
{
    if (PyLong_Check(arg))
    {
        long height = PyLong_AsLong(arg);
        if (PyErr_Occurred())
        {
            return NULL;
        }

        if (height < INT_MIN || height > INT_MAX)
        {
            PyErr_SetString(PyExc_ValueError, "Scope height must fit a C integer.");

            return NULL;
        }

        self->height = (int)height;
    }

    Py_RETURN_NONE;
}

static PyObject *Scope_setFunc(Scope *self, PyObject *arg)
{
    if (!PyCallable_Check(arg))
    {
        PyErr_SetString(PyExc_TypeError, "The function attribute must be callable.");

        return NULL;
    }

    PyObject *previous = self->func;
    self->func = Py_NewRef(arg);
    Py_XDECREF(previous);

    Py_RETURN_NONE;
}

static PyObject *Scope_setPoll(Scope *self, PyObject *arg)
{
    if (PyLong_Check(arg))
    {
        long poll = PyLong_AsLong(arg);
        if (PyErr_Occurred())
        {
            return NULL;
        }

        self->poll = poll != 0;
    }

    Py_RETURN_NONE;
}

/* Python-visible references retained by Scope. */
static PyMemberDef Scope_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Scope, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Scope, stream), 0, "Stream object."},
    {"input", T_OBJECT_EX, offsetof(Scope, input), 0, "Input sound object."},
    {NULL}  /* Sentinel */
};

/* Scope display and scheduling methods. */
static PyMethodDef Scope_methods[] =
{
    {"getServer", (PyCFunction)Scope_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Scope_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Scope_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Scope_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"display", (PyCFunction)Scope_display, METH_NOARGS, "Computes the samples to draw."},
    {"setLength", (PyCFunction)Scope_setLength, METH_O, "Sets function's argument."},
    {"setGain", (PyCFunction)Scope_setGain, METH_O, "Sets gain compensation."},
    {"setWidth", (PyCFunction)Scope_setWidth, METH_O, "Sets the width of the display."},
    {"setHeight", (PyCFunction)Scope_setHeight, METH_O, "Sets the height of the display."},
    {"setFunc", (PyCFunction)Scope_setFunc, METH_O, "Sets callback function."},
    {"setPoll", (PyCFunction)Scope_setPoll, METH_O, "Activate/deactivate polling."},
    {NULL}  /* Sentinel */
};

/* Scope lifecycle and attribute slots. */
static PyType_Slot ScopeType_slots[] =
{
    {Py_tp_dealloc, Scope_dealloc},
    {Py_tp_doc, "Scope objects. Show the waveform of an input signal."},
    {Py_tp_traverse, Scope_traverse},
    {Py_tp_clear, Scope_clear},
    {Py_tp_methods, Scope_methods},
    {Py_tp_members, Scope_members},
    {Py_tp_new, Scope_new},
    {0, NULL}
};

/* Python Scope type retained in pyo. */
static PyType_Spec ScopeType_spec =
{
    "_pyo.Scope_base",
    sizeof(Scope),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    ScopeType_slots
};

PyTypeObject *PyoCreateScopeType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ScopeType_spec, NULL);
}


/* Python references and the owned native PeakAmp processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_peak_amp dsp;
} PeakAmp;

static void PeakAmp_compute_next_data_frame(PeakAmp *self)
{
    asig_peak_amp_process(&self->dsp);
}

static int PeakAmp_traverse(PeakAmp *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int PeakAmp_clear(PeakAmp *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_peak_amp_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);

    return 0;
}

static void PeakAmp_dealloc(PeakAmp *self)
{
    pyo_GC_UNTRACK(self);
    PeakAmp_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *PeakAmp_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    PeakAmp *self = (PeakAmp *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(PeakAmp_compute_next_data_frame));

    /* Public constructor argument order. */
    static char *kwlist[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OO", kwlist, &input, &mul, &add))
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
    asig_status status = asig_peak_amp_init_from_server(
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
            PyErr_SetString(PyExc_ValueError, "Invalid PeakAmp configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

    Stream_bindCore(self->stream, asig_peak_amp_get_stream(&self->dsp));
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

static PyObject *PeakAmp_getServer(PeakAmp *self)
{
    GET_SERVER
}

static PyObject *PeakAmp_getStream(PeakAmp *self)
{
    GET_STREAM
}

static PyObject *PeakAmp_setMul(PeakAmp *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *PeakAmp_setAdd(PeakAmp *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *PeakAmp_setSub(PeakAmp *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *PeakAmp_setDiv(PeakAmp *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *PeakAmp_play(PeakAmp *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *PeakAmp_stop(PeakAmp *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *PeakAmp_multiply(PeakAmp *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *PeakAmp_inplace_multiply(PeakAmp *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *PeakAmp_add(PeakAmp *self, PyObject *arg)
{
    ADD
}

static PyObject *PeakAmp_inplace_add(PeakAmp *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *PeakAmp_sub(PeakAmp *self, PyObject *arg)
{
    SUB
}

static PyObject *PeakAmp_inplace_sub(PeakAmp *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *PeakAmp_div(PeakAmp *self, PyObject *arg)
{
    DIV
}

static PyObject *PeakAmp_inplace_div(PeakAmp *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *PeakAmp_getValue(PeakAmp *self)
{
    return PyFloat_FromDouble(asig_peak_amp_get_value(&self->dsp));
}

static PyObject *PeakAmp_getMulAttribute(PeakAmp *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int PeakAmp_setMulAttribute(PeakAmp *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = PeakAmp_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *PeakAmp_getAddAttribute(PeakAmp *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int PeakAmp_setAddAttribute(PeakAmp *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = PeakAmp_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Arithmetic properties backed by native state. */
static PyGetSetDef PeakAmp_getset[] = {
    {"mul", (getter)PeakAmp_getMulAttribute, (setter)PeakAmp_setMulAttribute, NULL, NULL},
    {"add", (getter)PeakAmp_getAddAttribute, (setter)PeakAmp_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python PyMemberDef declarations. */
static PyMemberDef PeakAmp_members[] =
{
    {"server", T_OBJECT_EX, offsetof(PeakAmp, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(PeakAmp, stream), 0, "Stream object."},
    {"input", T_OBJECT_EX, offsetof(PeakAmp, input), 0, "Input sound object."},
    {NULL}  /* Sentinel */
};

/* Python PyMethodDef declarations. */
static PyMethodDef PeakAmp_methods[] =
{
    {"getServer", (PyCFunction)PeakAmp_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)PeakAmp_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)PeakAmp_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)PeakAmp_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"getValue", (PyCFunction)PeakAmp_getValue, METH_NOARGS, "Returns the current peaking value."},
    {"setMul", (PyCFunction)PeakAmp_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)PeakAmp_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)PeakAmp_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)PeakAmp_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python PyType_Slot declarations. */
static PyType_Slot PeakAmpType_slots[] =
{
    {Py_tp_dealloc, PeakAmp_dealloc},
    {Py_tp_doc, "PeakAmp objects. Envelope follower."},
    {Py_tp_traverse, PeakAmp_traverse},
    {Py_tp_clear, PeakAmp_clear},
    {Py_tp_methods, PeakAmp_methods},
    {Py_tp_members, PeakAmp_members},
    {Py_tp_getset, PeakAmp_getset},
    {Py_nb_add, PeakAmp_add},
    {Py_nb_subtract, PeakAmp_sub},
    {Py_nb_multiply, PeakAmp_multiply},
    {Py_nb_true_divide, PeakAmp_div},
    {Py_nb_inplace_add, PeakAmp_inplace_add},
    {Py_nb_inplace_subtract, PeakAmp_inplace_sub},
    {Py_nb_inplace_multiply, PeakAmp_inplace_multiply},
    {Py_nb_inplace_true_divide, PeakAmp_inplace_div},
    {Py_tp_new, PeakAmp_new},
    {0, NULL}
};

/* Python PyType_Spec declarations. */
static PyType_Spec PeakAmpType_spec =
{
    "_pyo.PeakAmp_base",
    sizeof(PeakAmp),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    PeakAmpType_slots
};

PyTypeObject *PyoCreatePeakAmpType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &PeakAmpType_spec, NULL);
}

/* Python references and the owned native RMS processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_rms dsp;
} RMS;

static void RMS_compute_next_data_frame(RMS *self)
{
    asig_rms_process(&self->dsp);
}

static int RMS_traverse(RMS *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int RMS_clear(RMS *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_rms_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);

    return 0;
}

static void RMS_dealloc(RMS *self)
{
    pyo_GC_UNTRACK(self);
    RMS_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *RMS_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    RMS *self = (RMS *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(RMS_compute_next_data_frame));

    /* Public constructor argument order. */
    static char *kwlist[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OO", kwlist, &input, &mul, &add))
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
    asig_status status = asig_rms_init_from_server(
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
            PyErr_SetString(PyExc_ValueError, "Invalid RMS configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

    Stream_bindCore(self->stream, asig_rms_get_stream(&self->dsp));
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

static PyObject *RMS_getServer(RMS *self)
{
    GET_SERVER
}

static PyObject *RMS_getStream(RMS *self)
{
    GET_STREAM
}

static PyObject *RMS_setMul(RMS *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *RMS_setAdd(RMS *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *RMS_setSub(RMS *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *RMS_setDiv(RMS *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *RMS_play(RMS *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *RMS_stop(RMS *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *RMS_multiply(RMS *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *RMS_inplace_multiply(RMS *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *RMS_add(RMS *self, PyObject *arg)
{
    ADD
}

static PyObject *RMS_inplace_add(RMS *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *RMS_sub(RMS *self, PyObject *arg)
{
    SUB
}

static PyObject *RMS_inplace_sub(RMS *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *RMS_div(RMS *self, PyObject *arg)
{
    DIV
}

static PyObject *RMS_inplace_div(RMS *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *RMS_getValue(RMS *self)
{
    return PyFloat_FromDouble(asig_rms_get_value(&self->dsp));
}

static PyObject *RMS_getMulAttribute(RMS *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int RMS_setMulAttribute(RMS *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = RMS_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *RMS_getAddAttribute(RMS *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int RMS_setAddAttribute(RMS *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = RMS_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Arithmetic properties backed by native state. */
static PyGetSetDef RMS_getset[] = {
    {"mul", (getter)RMS_getMulAttribute, (setter)RMS_setMulAttribute, NULL, NULL},
    {"add", (getter)RMS_getAddAttribute, (setter)RMS_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Python PyMemberDef declarations. */
static PyMemberDef RMS_members[] =
{
    {"server", T_OBJECT_EX, offsetof(RMS, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(RMS, stream), 0, "Stream object."},
    {"input", T_OBJECT_EX, offsetof(RMS, input), 0, "Input sound object."},
    {NULL}  /* Sentinel */
};

/* Python PyMethodDef declarations. */
static PyMethodDef RMS_methods[] =
{
    {"getServer", (PyCFunction)RMS_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)RMS_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)RMS_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)RMS_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"getValue", (PyCFunction)RMS_getValue, METH_NOARGS, "Returns the current peaking value."},
    {"setMul", (PyCFunction)RMS_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)RMS_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)RMS_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)RMS_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python PyType_Slot declarations. */
static PyType_Slot RMSType_slots[] =
{
    {Py_tp_dealloc, RMS_dealloc},
    {Py_tp_doc, "RMS objects. Envelope follower."},
    {Py_tp_traverse, RMS_traverse},
    {Py_tp_clear, RMS_clear},
    {Py_tp_methods, RMS_methods},
    {Py_tp_members, RMS_members},
    {Py_tp_getset, RMS_getset},
    {Py_nb_add, RMS_add},
    {Py_nb_subtract, RMS_sub},
    {Py_nb_multiply, RMS_multiply},
    {Py_nb_true_divide, RMS_div},
    {Py_nb_inplace_add, RMS_inplace_add},
    {Py_nb_inplace_subtract, RMS_inplace_sub},
    {Py_nb_inplace_multiply, RMS_inplace_multiply},
    {Py_nb_inplace_true_divide, RMS_inplace_div},
    {Py_tp_new, RMS_new},
    {0, NULL}
};

/* Python PyType_Spec declarations. */
static PyType_Spec RMSType_spec =
{
    "_pyo.RMS_base",
    sizeof(RMS),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    RMSType_slots
};

PyTypeObject *PyoCreateRMSType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &RMSType_spec, NULL);
}
