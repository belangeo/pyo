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

/* Report native preparation and connection failures before committing binding references. */
static int dynamics_status(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid dynamics configuration or connection.");
    }

    return -1;
}

/* Python source references and owned native compress processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter thresh;
    AsigParameter ratio;
    AsigParameter risetime;
    AsigParameter falltime;
    asig_compress dsp;
} Compress;

static void Compress_compute_next_data_frame(Compress *self)
{
    asig_compress_process(&self->dsp);
}

static int Compress_traverse(Compress *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->thresh.object);
    Py_VISIT(self->thresh.stream);
    Py_VISIT(self->ratio.object);
    Py_VISIT(self->ratio.stream);
    Py_VISIT(self->risetime.object);
    Py_VISIT(self->risetime.stream);
    Py_VISIT(self->falltime.object);
    Py_VISIT(self->falltime.stream);

    return 0;
}

static int Compress_clear(Compress *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_compress_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->thresh);
    Asig_ClearParameter(&self->ratio);
    Asig_ClearParameter(&self->risetime);
    Asig_ClearParameter(&self->falltime);

    return 0;
}

static void Compress_dealloc(Compress *self)
{
    pyo_GC_UNTRACK(self);
    Compress_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Compress_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *thresh = NULL;
    PyObject *ratio = NULL;
    PyObject *risetime = NULL;
    PyObject *falltime = NULL;
    PyObject *lookahead = NULL;
    PyObject *knee = NULL;
    int output_amp = 0;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "thresh", "ratio", "risetime", "falltime", "lookahead", "knee", "outputAmp", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOOOOiOO",
        keywords,
        &input,
        &thresh,
        &ratio,
        &risetime,
        &falltime,
        &lookahead,
        &knee,
        &output_amp,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Compress *self = (Compress *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_compress_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        NULL
    );
    if (dynamics_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Compress_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (dynamics_status(asig_compress_set_output_amp(&self->dsp, output_amp)) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    if (thresh)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setThresh", thresh);
    }

    if (ratio)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setRatio", ratio);
    }

    if (risetime)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setRiseTime", risetime);
    }

    if (falltime)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFallTime", falltime);
    }

    if (lookahead)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setLookAhead", lookahead);
    }

    if (knee)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setKnee", knee);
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

static PyObject *Compress_getServer(Compress *self)
{
    GET_SERVER
}

static PyObject *Compress_getStream(Compress *self)
{
    GET_STREAM
}

static PyObject *Compress_setMul(Compress *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Compress_setAdd(Compress *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Compress_setSub(Compress *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Compress_setDiv(Compress *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Compress_play(Compress *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Compress_out(Compress *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Compress_stop(Compress *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Compress_multiply(Compress *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Compress_inplace_multiply(Compress *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Compress_add(Compress *self, PyObject *arg)
{
    ADD
}

static PyObject *Compress_inplace_add(Compress *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Compress_sub(Compress *self, PyObject *arg)
{
    SUB
}

static PyObject *Compress_inplace_sub(Compress *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Compress_div(Compress *self, PyObject *arg)
{
    DIV
}

static PyObject *Compress_inplace_div(Compress *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Compress_getMulAttribute(Compress *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Compress_setMulAttribute(Compress *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Compress_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Compress_getAddAttribute(Compress *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Compress_setAddAttribute(Compress *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Compress_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Compress_getInputAttribute(Compress *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int Compress_setInputAttribute(Compress *self, PyObject *value, void *closure)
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

    if (asig_compress_set_input(&self->dsp, stream->core) != ASIG_OK)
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

static void Compress_applyThresh(void *context, double value, const asig_stream *source)
{
    asig_compress *self = context;
    asig_status status;
    if (source)
    {
        status = asig_compress_set_thresh_stream(self, source);
    }
    else
    {
        status = asig_compress_set_thresh(self, value);
    }

    dynamics_status(status);
}

static PyObject *Compress_setThresh(Compress *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->thresh, Compress_applyThresh, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Compress_getThreshAttribute(Compress *self, void *closure)
{
    return Asig_GetParameter(&self->thresh, self->dsp.thresh);
}

static int Compress_setThreshAttribute(Compress *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete thresh.");

        return -1;
    }

    PyObject *result = Compress_setThresh(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Compress_applyRatio(void *context, double value, const asig_stream *source)
{
    asig_compress *self = context;
    asig_status status;
    if (source)
    {
        status = asig_compress_set_ratio_stream(self, source);
    }
    else
    {
        status = asig_compress_set_ratio(self, value);
    }

    dynamics_status(status);
}

static PyObject *Compress_setRatio(Compress *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->ratio, Compress_applyRatio, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Compress_getRatioAttribute(Compress *self, void *closure)
{
    return Asig_GetParameter(&self->ratio, self->dsp.ratio);
}

static int Compress_setRatioAttribute(Compress *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete ratio.");

        return -1;
    }

    PyObject *result = Compress_setRatio(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Compress_applyRiseTime(void *context, double value, const asig_stream *source)
{
    asig_compress *self = context;
    asig_status status;
    if (source)
    {
        status = asig_compress_set_risetime_stream(self, source);
    }
    else
    {
        status = asig_compress_set_risetime(self, value);
    }

    dynamics_status(status);
}

static PyObject *Compress_setRiseTime(Compress *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->risetime, Compress_applyRiseTime, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Compress_getRiseTimeAttribute(Compress *self, void *closure)
{
    return Asig_GetParameter(&self->risetime, self->dsp.risetime);
}

static int Compress_setRiseTimeAttribute(Compress *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete risetime.");

        return -1;
    }

    PyObject *result = Compress_setRiseTime(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Compress_applyFallTime(void *context, double value, const asig_stream *source)
{
    asig_compress *self = context;
    asig_status status;
    if (source)
    {
        status = asig_compress_set_falltime_stream(self, source);
    }
    else
    {
        status = asig_compress_set_falltime(self, value);
    }

    dynamics_status(status);
}

static PyObject *Compress_setFallTime(Compress *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->falltime, Compress_applyFallTime, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Compress_getFallTimeAttribute(Compress *self, void *closure)
{
    return Asig_GetParameter(&self->falltime, self->dsp.falltime);
}

static int Compress_setFallTimeAttribute(Compress *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete falltime.");

        return -1;
    }

    PyObject *result = Compress_setFallTime(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Compress_setLookAhead(Compress *self, PyObject *arg)
{
    if (PyNumber_Check(arg))
    {
        double value = PyFloat_AsDouble(arg);
        if (PyErr_Occurred() || dynamics_status(asig_compress_set_lookahead(&self->dsp, value)) < 0)
        {
            return NULL;
        }
    }

    Py_RETURN_NONE;
}

static PyObject *Compress_setKnee(Compress *self, PyObject *arg)
{
    if (PyNumber_Check(arg))
    {
        double value = PyFloat_AsDouble(arg);
        if (PyErr_Occurred() || dynamics_status(asig_compress_set_knee(&self->dsp, value)) < 0)
        {
            return NULL;
        }
    }

    Py_RETURN_NONE;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef Compress_getset[] =
{
    {"thresh", (getter)Compress_getThreshAttribute, (setter)Compress_setThreshAttribute, NULL, NULL},
    {"ratio", (getter)Compress_getRatioAttribute, (setter)Compress_setRatioAttribute, NULL, NULL},
    {"risetime", (getter)Compress_getRiseTimeAttribute, (setter)Compress_setRiseTimeAttribute, NULL, NULL},
    {"falltime", (getter)Compress_getFallTimeAttribute, (setter)Compress_setFallTimeAttribute, NULL, NULL},

    {"input", (getter)Compress_getInputAttribute, (setter)Compress_setInputAttribute, NULL, NULL},
    {"mul", (getter)Compress_getMulAttribute, (setter)Compress_setMulAttribute, NULL, NULL},
    {"add", (getter)Compress_getAddAttribute, (setter)Compress_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Dynamics PyMemberDef declarations. */
static PyMemberDef Compress_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Compress, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Compress, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Dynamics PyMethodDef declarations. */
static PyMethodDef Compress_methods[] =
{
    {"getServer", (PyCFunction)Compress_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Compress_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Compress_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Compress_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Compress_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setThresh", (PyCFunction)Compress_setThresh, METH_O, "Sets compressor threshold."},
    {"setRatio", (PyCFunction)Compress_setRatio, METH_O, "Sets compressor ratio."},
    {"setRiseTime", (PyCFunction)Compress_setRiseTime, METH_O, "Sets rising portamento time in seconds."},
    {"setFallTime", (PyCFunction)Compress_setFallTime, METH_O, "Sets falling portamento time in seconds."},
    {"setLookAhead", (PyCFunction)Compress_setLookAhead, METH_O, "Sets look ahead time in ms."},
    {"setKnee", (PyCFunction)Compress_setKnee, METH_O, "Sets the knee between 0 (hard) and 1 (soft)."},
    {"setMul", (PyCFunction)Compress_setMul, METH_O, "Sets mul factor."},
    {"setAdd", (PyCFunction)Compress_setAdd, METH_O, "Sets add factor."},
    {"setSub", (PyCFunction)Compress_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Compress_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Dynamics PyType_Slot declarations. */
static PyType_Slot CompressType_slots[] =
{
    {Py_tp_dealloc, Compress_dealloc},
    {Py_tp_doc, "Compress objects. Compress audio signal by a certain ratio above a threshold."},
    {Py_tp_traverse, Compress_traverse},
    {Py_tp_clear, Compress_clear},
    {Py_tp_methods, Compress_methods},
    {Py_tp_members, Compress_members},
    {Py_tp_getset, Compress_getset},
    {Py_nb_add, Compress_add},
    {Py_nb_subtract, Compress_sub},
    {Py_nb_multiply, Compress_multiply},
    {Py_nb_true_divide, Compress_div},
    {Py_nb_inplace_add, Compress_inplace_add},
    {Py_nb_inplace_subtract, Compress_inplace_sub},
    {Py_nb_inplace_multiply, Compress_inplace_multiply},
    {Py_nb_inplace_true_divide, Compress_inplace_div},
    {Py_tp_new, Compress_new},
    {0, NULL}
};

/* Dynamics PyType_Spec declarations. */
static PyType_Spec CompressType_spec =
{
    "_pyo.Compress_base",
    sizeof(Compress),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    CompressType_slots
};

PyTypeObject *PyoCreateCompressType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &CompressType_spec, NULL);
}

/* Python source references and owned native gate processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter thresh;
    AsigParameter risetime;
    AsigParameter falltime;
    asig_gate dsp;
} Gate;

static void Gate_compute_next_data_frame(Gate *self)
{
    asig_gate_process(&self->dsp);
}

static int Gate_traverse(Gate *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->thresh.object);
    Py_VISIT(self->thresh.stream);
    Py_VISIT(self->risetime.object);
    Py_VISIT(self->risetime.stream);
    Py_VISIT(self->falltime.object);
    Py_VISIT(self->falltime.stream);

    return 0;
}

static int Gate_clear(Gate *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_gate_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->thresh);
    Asig_ClearParameter(&self->risetime);
    Asig_ClearParameter(&self->falltime);

    return 0;
}

static void Gate_dealloc(Gate *self)
{
    pyo_GC_UNTRACK(self);
    Gate_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Gate_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *thresh = NULL;
    PyObject *risetime = NULL;
    PyObject *falltime = NULL;
    PyObject *lookahead = NULL;
    int output_amp = 0;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "thresh", "risetime", "falltime", "lookahead", "outputAmp", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOOiOO",
        keywords,
        &input,
        &thresh,
        &risetime,
        &falltime,
        &lookahead,
        &output_amp,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Gate *self = (Gate *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_gate_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        NULL
    );
    if (dynamics_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Gate_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (dynamics_status(asig_gate_set_output_amp(&self->dsp, output_amp)) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    if (thresh)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setThresh", thresh);
    }

    if (risetime)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setRiseTime", risetime);
    }

    if (falltime)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFallTime", falltime);
    }

    if (lookahead)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setLookAhead", lookahead);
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

static PyObject *Gate_getServer(Gate *self)
{
    GET_SERVER
}

static PyObject *Gate_getStream(Gate *self)
{
    GET_STREAM
}

static PyObject *Gate_setMul(Gate *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Gate_setAdd(Gate *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Gate_setSub(Gate *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Gate_setDiv(Gate *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Gate_play(Gate *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Gate_out(Gate *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Gate_stop(Gate *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Gate_multiply(Gate *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Gate_inplace_multiply(Gate *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Gate_add(Gate *self, PyObject *arg)
{
    ADD
}

static PyObject *Gate_inplace_add(Gate *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Gate_sub(Gate *self, PyObject *arg)
{
    SUB
}

static PyObject *Gate_inplace_sub(Gate *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Gate_div(Gate *self, PyObject *arg)
{
    DIV
}

static PyObject *Gate_inplace_div(Gate *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Gate_getMulAttribute(Gate *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Gate_setMulAttribute(Gate *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Gate_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Gate_getAddAttribute(Gate *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Gate_setAddAttribute(Gate *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Gate_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Gate_getInputAttribute(Gate *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int Gate_setInputAttribute(Gate *self, PyObject *value, void *closure)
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

    if (asig_gate_set_input(&self->dsp, stream->core) != ASIG_OK)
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

static void Gate_applyThresh(void *context, double value, const asig_stream *source)
{
    asig_gate *self = context;
    asig_status status;
    if (source)
    {
        status = asig_gate_set_thresh_stream(self, source);
    }
    else
    {
        status = asig_gate_set_thresh(self, value);
    }

    dynamics_status(status);
}

static PyObject *Gate_setThresh(Gate *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->thresh, Gate_applyThresh, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Gate_getThreshAttribute(Gate *self, void *closure)
{
    return Asig_GetParameter(&self->thresh, self->dsp.thresh);
}

static int Gate_setThreshAttribute(Gate *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete thresh.");

        return -1;
    }

    PyObject *result = Gate_setThresh(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Gate_applyRiseTime(void *context, double value, const asig_stream *source)
{
    asig_gate *self = context;
    asig_status status;
    if (source)
    {
        status = asig_gate_set_risetime_stream(self, source);
    }
    else
    {
        status = asig_gate_set_risetime(self, value);
    }

    dynamics_status(status);
}

static PyObject *Gate_setRiseTime(Gate *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->risetime, Gate_applyRiseTime, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Gate_getRiseTimeAttribute(Gate *self, void *closure)
{
    return Asig_GetParameter(&self->risetime, self->dsp.risetime);
}

static int Gate_setRiseTimeAttribute(Gate *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete risetime.");

        return -1;
    }

    PyObject *result = Gate_setRiseTime(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Gate_applyFallTime(void *context, double value, const asig_stream *source)
{
    asig_gate *self = context;
    asig_status status;
    if (source)
    {
        status = asig_gate_set_falltime_stream(self, source);
    }
    else
    {
        status = asig_gate_set_falltime(self, value);
    }

    dynamics_status(status);
}

static PyObject *Gate_setFallTime(Gate *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->falltime, Gate_applyFallTime, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Gate_getFallTimeAttribute(Gate *self, void *closure)
{
    return Asig_GetParameter(&self->falltime, self->dsp.falltime);
}

static int Gate_setFallTimeAttribute(Gate *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete falltime.");

        return -1;
    }

    PyObject *result = Gate_setFallTime(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Gate_setLookAhead(Gate *self, PyObject *arg)
{
    if (PyNumber_Check(arg))
    {
        double value = PyFloat_AsDouble(arg);
        if (PyErr_Occurred() || dynamics_status(asig_gate_set_lookahead(&self->dsp, value)) < 0)
        {
            return NULL;
        }
    }

    Py_RETURN_NONE;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef Gate_getset[] =
{
    {"thresh", (getter)Gate_getThreshAttribute, (setter)Gate_setThreshAttribute, NULL, NULL},
    {"risetime", (getter)Gate_getRiseTimeAttribute, (setter)Gate_setRiseTimeAttribute, NULL, NULL},
    {"falltime", (getter)Gate_getFallTimeAttribute, (setter)Gate_setFallTimeAttribute, NULL, NULL},

    {"input", (getter)Gate_getInputAttribute, (setter)Gate_setInputAttribute, NULL, NULL},
    {"mul", (getter)Gate_getMulAttribute, (setter)Gate_setMulAttribute, NULL, NULL},
    {"add", (getter)Gate_getAddAttribute, (setter)Gate_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Dynamics PyMemberDef declarations. */
static PyMemberDef Gate_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Gate, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Gate, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Dynamics PyMethodDef declarations. */
static PyMethodDef Gate_methods[] =
{
    {"getServer", (PyCFunction)Gate_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Gate_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Gate_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Gate_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Gate_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setThresh", (PyCFunction)Gate_setThresh, METH_O, "Sets the threshold in dB."},
    {"setRiseTime", (PyCFunction)Gate_setRiseTime, METH_O, "Sets filter risetime in second."},
    {"setFallTime", (PyCFunction)Gate_setFallTime, METH_O, "Sets filter falltime in second."},
    {"setLookAhead", (PyCFunction)Gate_setLookAhead, METH_O, "Sets look ahead time in ms."},
    {"setMul", (PyCFunction)Gate_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Gate_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Gate_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Gate_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Dynamics PyType_Slot declarations. */
static PyType_Slot GateType_slots[] =
{
    {Py_tp_dealloc, Gate_dealloc},
    {Py_tp_doc, "Gate objects. Noise gate dynamic processor."},
    {Py_tp_traverse, Gate_traverse},
    {Py_tp_clear, Gate_clear},
    {Py_tp_methods, Gate_methods},
    {Py_tp_members, Gate_members},
    {Py_tp_getset, Gate_getset},
    {Py_nb_add, Gate_add},
    {Py_nb_subtract, Gate_sub},
    {Py_nb_multiply, Gate_multiply},
    {Py_nb_true_divide, Gate_div},
    {Py_nb_inplace_add, Gate_inplace_add},
    {Py_nb_inplace_subtract, Gate_inplace_sub},
    {Py_nb_inplace_multiply, Gate_inplace_multiply},
    {Py_nb_inplace_true_divide, Gate_inplace_div},
    {Py_tp_new, Gate_new},
    {0, NULL}
};

/* Dynamics PyType_Spec declarations. */
static PyType_Spec GateType_spec =
{
    "_pyo.Gate_base",
    sizeof(Gate),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    GateType_slots
};

PyTypeObject *PyoCreateGateType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &GateType_spec, NULL);
}

/* Python source references and owned native balance processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter freq;
    PyObject *input2;
    Stream *input2_stream;
    asig_balance dsp;
} Balance;

static void Balance_compute_next_data_frame(Balance *self)
{
    asig_balance_process(&self->dsp);
}

static int Balance_traverse(Balance *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->input2);
    Py_VISIT(self->input2_stream);

    return 0;
}

static int Balance_clear(Balance *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_balance_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->freq);
    Py_CLEAR(self->input2_stream);
    Py_CLEAR(self->input2);

    return 0;
}

static void Balance_dealloc(Balance *self)
{
    pyo_GC_UNTRACK(self);
    Balance_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Balance_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *input2;
    PyObject *freq = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "input2", "freq", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO|OOO",
        keywords,
        &input,
        &input2,
        &freq,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Balance *self = (Balance *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    self->input2_stream = Asig_GetStream(input2, frames);
    if (!self->input2_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input2 = Py_NewRef(input2);
    asig_status status = asig_balance_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        self->input2_stream->core,
        NULL
    );
    if (dynamics_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Balance_compute_next_data_frame));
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

static PyObject *Balance_getServer(Balance *self)
{
    GET_SERVER
}

static PyObject *Balance_getStream(Balance *self)
{
    GET_STREAM
}

static PyObject *Balance_setMul(Balance *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Balance_setAdd(Balance *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Balance_setSub(Balance *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Balance_setDiv(Balance *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Balance_play(Balance *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Balance_out(Balance *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Balance_stop(Balance *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Balance_multiply(Balance *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Balance_inplace_multiply(Balance *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Balance_add(Balance *self, PyObject *arg)
{
    ADD
}

static PyObject *Balance_inplace_add(Balance *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Balance_sub(Balance *self, PyObject *arg)
{
    SUB
}

static PyObject *Balance_inplace_sub(Balance *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Balance_div(Balance *self, PyObject *arg)
{
    DIV
}

static PyObject *Balance_inplace_div(Balance *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Balance_getMulAttribute(Balance *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Balance_setMulAttribute(Balance *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Balance_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Balance_getAddAttribute(Balance *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Balance_setAddAttribute(Balance *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Balance_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Balance_getInputAttribute(Balance *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int Balance_setInputAttribute(Balance *self, PyObject *value, void *closure)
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

    if (asig_balance_set_input(&self->dsp, stream->core) != ASIG_OK)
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

static void Balance_applyFreq(void *context, double value, const asig_stream *source)
{
    asig_balance *self = context;
    asig_status status;
    if (source)
    {
        status = asig_balance_set_freq_stream(self, source);
    }
    else
    {
        status = asig_balance_set_freq(self, value);
    }

    dynamics_status(status);
}

static PyObject *Balance_setFreq(Balance *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, Balance_applyFreq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Balance_getFreqAttribute(Balance *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int Balance_setFreqAttribute(Balance *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = Balance_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Balance_getInput2Attribute(Balance *self, void *closure)
{
    return Py_NewRef(self->input2);
}

static int Balance_setInput2Attribute(Balance *self, PyObject *value, void *closure)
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

    if (asig_balance_set_input2(&self->dsp, stream->core) != ASIG_OK)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Invalid math input connection.");

        return -1;
    }

    PyObject *previous_input = self->input2;
    Stream *previous_stream = self->input2_stream;
    self->input2 = Py_NewRef(value);
    self->input2_stream = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef Balance_getset[] =
{
    {"freq", (getter)Balance_getFreqAttribute, (setter)Balance_setFreqAttribute, NULL, NULL},
    {"input2", (getter)Balance_getInput2Attribute, (setter)Balance_setInput2Attribute, NULL, NULL},

    {"input", (getter)Balance_getInputAttribute, (setter)Balance_setInputAttribute, NULL, NULL},
    {"mul", (getter)Balance_getMulAttribute, (setter)Balance_setMulAttribute, NULL, NULL},
    {"add", (getter)Balance_getAddAttribute, (setter)Balance_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Dynamics PyMemberDef declarations. */
static PyMemberDef Balance_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Balance, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Balance, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Dynamics PyMethodDef declarations. */
static PyMethodDef Balance_methods[] =
{
    {"getServer", (PyCFunction)Balance_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Balance_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Balance_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Balance_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Balance_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setFreq", (PyCFunction)Balance_setFreq, METH_O, "Sets filter cutoff frequency in cycle per second."},
    {"setMul", (PyCFunction)Balance_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Balance_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Balance_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Balance_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Dynamics PyType_Slot declarations. */
static PyType_Slot BalanceType_slots[] =
{
    {Py_tp_dealloc, Balance_dealloc},
    {Py_tp_doc, "Balance objects. The rms power of a signal is adjusted to match that of a comparator signal."},
    {Py_tp_traverse, Balance_traverse},
    {Py_tp_clear, Balance_clear},
    {Py_tp_methods, Balance_methods},
    {Py_tp_members, Balance_members},
    {Py_tp_getset, Balance_getset},
    {Py_nb_add, Balance_add},
    {Py_nb_subtract, Balance_sub},
    {Py_nb_multiply, Balance_multiply},
    {Py_nb_true_divide, Balance_div},
    {Py_nb_inplace_add, Balance_inplace_add},
    {Py_nb_inplace_subtract, Balance_inplace_sub},
    {Py_nb_inplace_multiply, Balance_inplace_multiply},
    {Py_nb_inplace_true_divide, Balance_inplace_div},
    {Py_tp_new, Balance_new},
    {0, NULL}
};

/* Dynamics PyType_Spec declarations. */
static PyType_Spec BalanceType_spec =
{
    "_pyo.Balance_base",
    sizeof(Balance),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    BalanceType_slots
};

PyTypeObject *PyoCreateBalanceType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &BalanceType_spec, NULL);
}

/* Python source references and owned native expand processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter downthresh;
    AsigParameter upthresh;
    AsigParameter ratio;
    AsigParameter risetime;
    AsigParameter falltime;
    asig_expand dsp;
} Expand;

static void Expand_compute_next_data_frame(Expand *self)
{
    asig_expand_process(&self->dsp);
}

static int Expand_traverse(Expand *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->downthresh.object);
    Py_VISIT(self->downthresh.stream);
    Py_VISIT(self->upthresh.object);
    Py_VISIT(self->upthresh.stream);
    Py_VISIT(self->ratio.object);
    Py_VISIT(self->ratio.stream);
    Py_VISIT(self->risetime.object);
    Py_VISIT(self->risetime.stream);
    Py_VISIT(self->falltime.object);
    Py_VISIT(self->falltime.stream);

    return 0;
}

static int Expand_clear(Expand *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_expand_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->downthresh);
    Asig_ClearParameter(&self->upthresh);
    Asig_ClearParameter(&self->ratio);
    Asig_ClearParameter(&self->risetime);
    Asig_ClearParameter(&self->falltime);

    return 0;
}

static void Expand_dealloc(Expand *self)
{
    pyo_GC_UNTRACK(self);
    Expand_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Expand_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *downthresh = NULL;
    PyObject *upthresh = NULL;
    PyObject *ratio = NULL;
    PyObject *risetime = NULL;
    PyObject *falltime = NULL;
    PyObject *lookahead = NULL;
    int output_amp = 0;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "downthresh", "upthresh", "ratio", "risetime", "falltime", "lookahead", "outputAmp", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOOOOiOO",
        keywords,
        &input,
        &downthresh,
        &upthresh,
        &ratio,
        &risetime,
        &falltime,
        &lookahead,
        &output_amp,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Expand *self = (Expand *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_expand_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        NULL
    );
    if (dynamics_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Expand_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (dynamics_status(asig_expand_set_output_amp(&self->dsp, output_amp)) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    if (downthresh)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDownThresh", downthresh);
    }

    if (upthresh)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setUpThresh", upthresh);
    }

    if (ratio)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setRatio", ratio);
    }

    if (risetime)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setRiseTime", risetime);
    }

    if (falltime)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFallTime", falltime);
    }

    if (lookahead)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setLookAhead", lookahead);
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

static PyObject *Expand_getServer(Expand *self)
{
    GET_SERVER
}

static PyObject *Expand_getStream(Expand *self)
{
    GET_STREAM
}

static PyObject *Expand_setMul(Expand *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Expand_setAdd(Expand *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Expand_setSub(Expand *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Expand_setDiv(Expand *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Expand_play(Expand *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Expand_out(Expand *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Expand_stop(Expand *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Expand_multiply(Expand *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Expand_inplace_multiply(Expand *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Expand_add(Expand *self, PyObject *arg)
{
    ADD
}

static PyObject *Expand_inplace_add(Expand *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Expand_sub(Expand *self, PyObject *arg)
{
    SUB
}

static PyObject *Expand_inplace_sub(Expand *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Expand_div(Expand *self, PyObject *arg)
{
    DIV
}

static PyObject *Expand_inplace_div(Expand *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Expand_getMulAttribute(Expand *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Expand_setMulAttribute(Expand *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Expand_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Expand_getAddAttribute(Expand *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Expand_setAddAttribute(Expand *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Expand_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Expand_getInputAttribute(Expand *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int Expand_setInputAttribute(Expand *self, PyObject *value, void *closure)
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

    if (asig_expand_set_input(&self->dsp, stream->core) != ASIG_OK)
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

static void Expand_applyDownThresh(void *context, double value, const asig_stream *source)
{
    asig_expand *self = context;
    asig_status status;
    if (source)
    {
        status = asig_expand_set_downthresh_stream(self, source);
    }
    else
    {
        status = asig_expand_set_downthresh(self, value);
    }

    dynamics_status(status);
}

static PyObject *Expand_setDownThresh(Expand *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->downthresh, Expand_applyDownThresh, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Expand_getDownThreshAttribute(Expand *self, void *closure)
{
    return Asig_GetParameter(&self->downthresh, self->dsp.downthresh);
}

static int Expand_setDownThreshAttribute(Expand *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete downthresh.");

        return -1;
    }

    PyObject *result = Expand_setDownThresh(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Expand_applyUpThresh(void *context, double value, const asig_stream *source)
{
    asig_expand *self = context;
    asig_status status;
    if (source)
    {
        status = asig_expand_set_upthresh_stream(self, source);
    }
    else
    {
        status = asig_expand_set_upthresh(self, value);
    }

    dynamics_status(status);
}

static PyObject *Expand_setUpThresh(Expand *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->upthresh, Expand_applyUpThresh, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Expand_getUpThreshAttribute(Expand *self, void *closure)
{
    return Asig_GetParameter(&self->upthresh, self->dsp.upthresh);
}

static int Expand_setUpThreshAttribute(Expand *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete upthresh.");

        return -1;
    }

    PyObject *result = Expand_setUpThresh(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Expand_applyRatio(void *context, double value, const asig_stream *source)
{
    asig_expand *self = context;
    asig_status status;
    if (source)
    {
        status = asig_expand_set_ratio_stream(self, source);
    }
    else
    {
        status = asig_expand_set_ratio(self, value);
    }

    dynamics_status(status);
}

static PyObject *Expand_setRatio(Expand *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->ratio, Expand_applyRatio, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Expand_getRatioAttribute(Expand *self, void *closure)
{
    return Asig_GetParameter(&self->ratio, self->dsp.ratio);
}

static int Expand_setRatioAttribute(Expand *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete ratio.");

        return -1;
    }

    PyObject *result = Expand_setRatio(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Expand_applyRiseTime(void *context, double value, const asig_stream *source)
{
    asig_expand *self = context;
    asig_status status;
    if (source)
    {
        status = asig_expand_set_risetime_stream(self, source);
    }
    else
    {
        status = asig_expand_set_risetime(self, value);
    }

    dynamics_status(status);
}

static PyObject *Expand_setRiseTime(Expand *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->risetime, Expand_applyRiseTime, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Expand_getRiseTimeAttribute(Expand *self, void *closure)
{
    return Asig_GetParameter(&self->risetime, self->dsp.risetime);
}

static int Expand_setRiseTimeAttribute(Expand *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete risetime.");

        return -1;
    }

    PyObject *result = Expand_setRiseTime(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Expand_applyFallTime(void *context, double value, const asig_stream *source)
{
    asig_expand *self = context;
    asig_status status;
    if (source)
    {
        status = asig_expand_set_falltime_stream(self, source);
    }
    else
    {
        status = asig_expand_set_falltime(self, value);
    }

    dynamics_status(status);
}

static PyObject *Expand_setFallTime(Expand *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->falltime, Expand_applyFallTime, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Expand_getFallTimeAttribute(Expand *self, void *closure)
{
    return Asig_GetParameter(&self->falltime, self->dsp.falltime);
}

static int Expand_setFallTimeAttribute(Expand *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete falltime.");

        return -1;
    }

    PyObject *result = Expand_setFallTime(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Expand_setLookAhead(Expand *self, PyObject *arg)
{
    if (PyNumber_Check(arg))
    {
        double value = PyFloat_AsDouble(arg);
        if (PyErr_Occurred() || dynamics_status(asig_expand_set_lookahead(&self->dsp, value)) < 0)
        {
            return NULL;
        }
    }

    Py_RETURN_NONE;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef Expand_getset[] =
{
    {"downthresh", (getter)Expand_getDownThreshAttribute, (setter)Expand_setDownThreshAttribute, NULL, NULL},
    {"upthresh", (getter)Expand_getUpThreshAttribute, (setter)Expand_setUpThreshAttribute, NULL, NULL},
    {"ratio", (getter)Expand_getRatioAttribute, (setter)Expand_setRatioAttribute, NULL, NULL},
    {"risetime", (getter)Expand_getRiseTimeAttribute, (setter)Expand_setRiseTimeAttribute, NULL, NULL},
    {"falltime", (getter)Expand_getFallTimeAttribute, (setter)Expand_setFallTimeAttribute, NULL, NULL},

    {"input", (getter)Expand_getInputAttribute, (setter)Expand_setInputAttribute, NULL, NULL},
    {"mul", (getter)Expand_getMulAttribute, (setter)Expand_setMulAttribute, NULL, NULL},
    {"add", (getter)Expand_getAddAttribute, (setter)Expand_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Dynamics PyMemberDef declarations. */
static PyMemberDef Expand_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Expand, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Expand, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Dynamics PyMethodDef declarations. */
static PyMethodDef Expand_methods[] =
{
    {"getServer", (PyCFunction)Expand_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Expand_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Expand_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Expand_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Expand_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setDownThresh", (PyCFunction)Expand_setDownThresh, METH_O, "Sets expander lower threshold."},
    {"setUpThresh", (PyCFunction)Expand_setUpThresh, METH_O, "Sets expander upper threshold."},
    {"setRatio", (PyCFunction)Expand_setRatio, METH_O, "Sets expander ratio."},
    {"setRiseTime", (PyCFunction)Expand_setRiseTime, METH_O, "Sets rising portamento time in seconds."},
    {"setFallTime", (PyCFunction)Expand_setFallTime, METH_O, "Sets falling portamento time in seconds."},
    {"setLookAhead", (PyCFunction)Expand_setLookAhead, METH_O, "Sets look ahead time in ms."},
    {"setMul", (PyCFunction)Expand_setMul, METH_O, "Sets mul factor."},
    {"setAdd", (PyCFunction)Expand_setAdd, METH_O, "Sets add factor."},
    {"setSub", (PyCFunction)Expand_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Expand_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Dynamics PyType_Slot declarations. */
static PyType_Slot ExpandType_slots[] =
{
    {Py_tp_dealloc, Expand_dealloc},
    {Py_tp_doc, "Expand objects. Expand audio signal by a certain ratio when below or above certain thresholds."},
    {Py_tp_traverse, Expand_traverse},
    {Py_tp_clear, Expand_clear},
    {Py_tp_methods, Expand_methods},
    {Py_tp_members, Expand_members},
    {Py_tp_getset, Expand_getset},
    {Py_nb_add, Expand_add},
    {Py_nb_subtract, Expand_sub},
    {Py_nb_multiply, Expand_multiply},
    {Py_nb_true_divide, Expand_div},
    {Py_nb_inplace_add, Expand_inplace_add},
    {Py_nb_inplace_subtract, Expand_inplace_sub},
    {Py_nb_inplace_multiply, Expand_inplace_multiply},
    {Py_nb_inplace_true_divide, Expand_inplace_div},
    {Py_tp_new, Expand_new},
    {0, NULL}
};

/* Dynamics PyType_Spec declarations. */
static PyType_Spec ExpandType_spec =
{
    "_pyo.Expand_base",
    sizeof(Expand),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    ExpandType_slots
};

PyTypeObject *PyoCreateExpandType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ExpandType_spec, NULL);
}
