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
#include <math.h>

#include "structmember.h"
#include "pyomodule.h"
#include "streammodule.h"
#include "servermodule.h"
#include "dummymodule.h"

#include "asigmodule.h"

/* Convert native preparation and connection status into a binding exception. */
static int delay_status(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid delay configuration or connection.");
    }

    return -1;
}

/* Python source references and owned native delay processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter delay;
    AsigParameter feedback;
    asig_delay dsp;
} Delay;

static void Delay_compute_next_data_frame(Delay *self)
{
    asig_delay_process(&self->dsp);
}

static int Delay_traverse(Delay *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->delay.object);
    Py_VISIT(self->delay.stream);
    Py_VISIT(self->feedback.object);
    Py_VISIT(self->feedback.stream);

    return 0;
}

static int Delay_clear(Delay *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_delay_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->delay);
    Asig_ClearParameter(&self->feedback);

    return 0;
}

static void Delay_dealloc(Delay *self)
{
    pyo_GC_UNTRACK(self);
    Delay_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Delay_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *delay = NULL;
    PyObject *feedback = NULL;
    double maxdelay = 1;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "delay", "feedback", "maxdelay", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOdOO",
        keywords,
        &input,
        &delay,
        &feedback,
        &maxdelay,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Delay *self = (Delay *)type->tp_alloc(type, 0);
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
    asig_status status = asig_delay_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        maxdelay,
        NULL
    );
    if (delay_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Delay_compute_next_data_frame));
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

static PyObject *Delay_getServer(Delay *self)
{
    GET_SERVER
}

static PyObject *Delay_getStream(Delay *self)
{
    GET_STREAM
}

static PyObject *Delay_setMul(Delay *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Delay_setAdd(Delay *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Delay_setSub(Delay *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Delay_setDiv(Delay *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Delay_play(Delay *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Delay_out(Delay *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Delay_stop(Delay *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Delay_multiply(Delay *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Delay_inplace_multiply(Delay *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Delay_add(Delay *self, PyObject *arg)
{
    ADD
}

static PyObject *Delay_inplace_add(Delay *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Delay_sub(Delay *self, PyObject *arg)
{
    SUB
}

static PyObject *Delay_inplace_sub(Delay *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Delay_div(Delay *self, PyObject *arg)
{
    DIV
}

static PyObject *Delay_inplace_div(Delay *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Delay_getMulAttribute(Delay *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Delay_setMulAttribute(Delay *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Delay_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Delay_getAddAttribute(Delay *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Delay_setAddAttribute(Delay *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Delay_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Delay_getInputAttribute(Delay *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int Delay_setInputAttribute(Delay *self, PyObject *value, void *closure)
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

    if (asig_delay_set_input(&self->dsp, stream->core) != ASIG_OK)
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

static void Delay_applyDelay(void *context, double value, const asig_stream *source)
{
    asig_delay *self = context;
    asig_status status;
    if (source)
    {
        status = asig_delay_set_delay_stream(self, source);
    }
    else
    {
        status = asig_delay_set_delay(self, value);
    }

    delay_status(status);
}

static PyObject *Delay_setDelay(Delay *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->delay, Delay_applyDelay, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Delay_getDelayAttribute(Delay *self, void *closure)
{
    return Asig_GetParameter(&self->delay, self->dsp.delay);
}

static int Delay_setDelayAttribute(Delay *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete delay.");

        return -1;
    }

    PyObject *result = Delay_setDelay(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Delay_applyFeedback(void *context, double value, const asig_stream *source)
{
    asig_delay *self = context;
    asig_status status;
    if (source)
    {
        status = asig_delay_set_feedback_stream(self, source);
    }
    else
    {
        status = asig_delay_set_feedback(self, value);
    }

    delay_status(status);
}

static PyObject *Delay_setFeedback(Delay *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->feedback, Delay_applyFeedback, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Delay_getFeedbackAttribute(Delay *self, void *closure)
{
    return Asig_GetParameter(&self->feedback, self->dsp.feedback);
}

static int Delay_setFeedbackAttribute(Delay *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete feedback.");

        return -1;
    }

    PyObject *result = Delay_setFeedback(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Delay_reset(Delay *self)
{
    asig_delay_reset(&self->dsp);

    Py_RETURN_NONE;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef Delay_getset[] =
{
    {"delay", (getter)Delay_getDelayAttribute, (setter)Delay_setDelayAttribute, NULL, NULL},
    {"feedback", (getter)Delay_getFeedbackAttribute, (setter)Delay_setFeedbackAttribute, NULL, NULL},

    {"input", (getter)Delay_getInputAttribute, (setter)Delay_setInputAttribute, NULL, NULL},
    {"mul", (getter)Delay_getMulAttribute, (setter)Delay_setMulAttribute, NULL, NULL},
    {"add", (getter)Delay_getAddAttribute, (setter)Delay_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Delay PyMemberDef declarations. */
static PyMemberDef Delay_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Delay, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Delay, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Delay PyMethodDef declarations. */
static PyMethodDef Delay_methods[] =
{
    {"getServer", (PyCFunction)Delay_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Delay_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Delay_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Delay_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Delay_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setDelay", (PyCFunction)Delay_setDelay, METH_O, "Sets delay time in seconds."},
    {"setFeedback", (PyCFunction)Delay_setFeedback, METH_O, "Sets feedback value between 0 -> 1."},
    {"reset", (PyCFunction)Delay_reset, METH_NOARGS, "Resets the memory buffer to zeros."},
    {"setMul", (PyCFunction)Delay_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Delay_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Delay_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Delay_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Delay PyType_Slot declarations. */
static PyType_Slot DelayType_slots[] =
{
    {Py_tp_dealloc, Delay_dealloc},
    {Py_tp_doc, "Delay objects. Delay signal by x samples."},
    {Py_tp_traverse, Delay_traverse},
    {Py_tp_clear, Delay_clear},
    {Py_tp_methods, Delay_methods},
    {Py_tp_members, Delay_members},
    {Py_tp_getset, Delay_getset},
    {Py_nb_add, Delay_add},
    {Py_nb_subtract, Delay_sub},
    {Py_nb_multiply, Delay_multiply},
    {Py_nb_true_divide, Delay_div},
    {Py_nb_inplace_add, Delay_inplace_add},
    {Py_nb_inplace_subtract, Delay_inplace_sub},
    {Py_nb_inplace_multiply, Delay_inplace_multiply},
    {Py_nb_inplace_true_divide, Delay_inplace_div},
    {Py_tp_new, Delay_new},
    {0, NULL}
};

/* Delay PyType_Spec declarations. */
static PyType_Spec DelayType_spec =
{
    "_pyo.Delay_base",
    sizeof(Delay),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    DelayType_slots
};

PyTypeObject *PyoCreateDelayType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &DelayType_spec, NULL);
}

/* Python source references and owned native s_delay processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter delay;
    asig_s_delay dsp;
} SDelay;

static void SDelay_compute_next_data_frame(SDelay *self)
{
    asig_s_delay_process(&self->dsp);
}

static int SDelay_traverse(SDelay *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->delay.object);
    Py_VISIT(self->delay.stream);

    return 0;
}

static int SDelay_clear(SDelay *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_s_delay_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->delay);

    return 0;
}

static void SDelay_dealloc(SDelay *self)
{
    pyo_GC_UNTRACK(self);
    SDelay_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *SDelay_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *delay = NULL;
    double maxdelay = 1;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "delay", "maxdelay", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OdOO",
        keywords,
        &input,
        &delay,
        &maxdelay,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    SDelay *self = (SDelay *)type->tp_alloc(type, 0);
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
    asig_status status = asig_s_delay_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        maxdelay,
        NULL
    );
    if (delay_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(SDelay_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (delay)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDelay", delay);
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

static PyObject *SDelay_getServer(SDelay *self)
{
    GET_SERVER
}

static PyObject *SDelay_getStream(SDelay *self)
{
    GET_STREAM
}

static PyObject *SDelay_setMul(SDelay *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *SDelay_setAdd(SDelay *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SDelay_setSub(SDelay *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SDelay_setDiv(SDelay *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *SDelay_play(SDelay *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *SDelay_out(SDelay *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *SDelay_stop(SDelay *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *SDelay_multiply(SDelay *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *SDelay_inplace_multiply(SDelay *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *SDelay_add(SDelay *self, PyObject *arg)
{
    ADD
}

static PyObject *SDelay_inplace_add(SDelay *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *SDelay_sub(SDelay *self, PyObject *arg)
{
    SUB
}

static PyObject *SDelay_inplace_sub(SDelay *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *SDelay_div(SDelay *self, PyObject *arg)
{
    DIV
}

static PyObject *SDelay_inplace_div(SDelay *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *SDelay_getMulAttribute(SDelay *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int SDelay_setMulAttribute(SDelay *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = SDelay_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SDelay_getAddAttribute(SDelay *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int SDelay_setAddAttribute(SDelay *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = SDelay_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SDelay_getInputAttribute(SDelay *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int SDelay_setInputAttribute(SDelay *self, PyObject *value, void *closure)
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

    if (asig_s_delay_set_input(&self->dsp, stream->core) != ASIG_OK)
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

static void SDelay_applyDelay(void *context, double value, const asig_stream *source)
{
    asig_s_delay *self = context;
    asig_status status;
    if (source)
    {
        status = asig_s_delay_set_delay_stream(self, source);
    }
    else
    {
        status = asig_s_delay_set_delay(self, value);
    }

    delay_status(status);
}

static PyObject *SDelay_setDelay(SDelay *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->delay, SDelay_applyDelay, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *SDelay_getDelayAttribute(SDelay *self, void *closure)
{
    return Asig_GetParameter(&self->delay, self->dsp.delay);
}

static int SDelay_setDelayAttribute(SDelay *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete delay.");

        return -1;
    }

    PyObject *result = SDelay_setDelay(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SDelay_reset(SDelay *self)
{
    asig_s_delay_reset(&self->dsp);

    Py_RETURN_NONE;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef SDelay_getset[] =
{
    {"delay", (getter)SDelay_getDelayAttribute, (setter)SDelay_setDelayAttribute, NULL, NULL},

    {"input", (getter)SDelay_getInputAttribute, (setter)SDelay_setInputAttribute, NULL, NULL},
    {"mul", (getter)SDelay_getMulAttribute, (setter)SDelay_setMulAttribute, NULL, NULL},
    {"add", (getter)SDelay_getAddAttribute, (setter)SDelay_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Delay PyMemberDef declarations. */
static PyMemberDef SDelay_members[] =
{
    {"server", T_OBJECT_EX, offsetof(SDelay, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(SDelay, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Delay PyMethodDef declarations. */
static PyMethodDef SDelay_methods[] =
{
    {"getServer", (PyCFunction)SDelay_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)SDelay_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)SDelay_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)SDelay_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)SDelay_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setDelay", (PyCFunction)SDelay_setDelay, METH_O, "Sets delay time in seconds."},
    {"reset", (PyCFunction)SDelay_reset, METH_NOARGS, "Resets the memory buffer to zeros."},
    {"setMul", (PyCFunction)SDelay_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)SDelay_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)SDelay_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)SDelay_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Delay PyType_Slot declarations. */
static PyType_Slot SDelayType_slots[] =
{
    {Py_tp_dealloc, SDelay_dealloc},
    {Py_tp_doc, "SDelay objects. Simple Delay with no interpolation and no feedback."},
    {Py_tp_traverse, SDelay_traverse},
    {Py_tp_clear, SDelay_clear},
    {Py_tp_methods, SDelay_methods},
    {Py_tp_members, SDelay_members},
    {Py_tp_getset, SDelay_getset},
    {Py_nb_add, SDelay_add},
    {Py_nb_subtract, SDelay_sub},
    {Py_nb_multiply, SDelay_multiply},
    {Py_nb_true_divide, SDelay_div},
    {Py_nb_inplace_add, SDelay_inplace_add},
    {Py_nb_inplace_subtract, SDelay_inplace_sub},
    {Py_nb_inplace_multiply, SDelay_inplace_multiply},
    {Py_nb_inplace_true_divide, SDelay_inplace_div},
    {Py_tp_new, SDelay_new},
    {0, NULL}
};

/* Delay PyType_Spec declarations. */
static PyType_Spec SDelayType_spec =
{
    "_pyo.SDelay_base",
    sizeof(SDelay),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    SDelayType_slots
};

PyTypeObject *PyoCreateSDelayType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SDelayType_spec, NULL);
}

/* Python source references and owned native waveguide processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter freq;
    AsigParameter dur;
    asig_waveguide dsp;
} Waveguide;

static void Waveguide_compute_next_data_frame(Waveguide *self)
{
    asig_waveguide_process(&self->dsp);
}

static int Waveguide_traverse(Waveguide *self, visitproc visit, void *arg)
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
    Py_VISIT(self->dur.object);
    Py_VISIT(self->dur.stream);

    return 0;
}

static int Waveguide_clear(Waveguide *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_waveguide_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->dur);

    return 0;
}

static void Waveguide_dealloc(Waveguide *self)
{
    pyo_GC_UNTRACK(self);
    Waveguide_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Waveguide_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *freq = NULL;
    PyObject *dur = NULL;
    double minfreq = 20;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq", "dur", "minfreq", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOdOO",
        keywords,
        &input,
        &freq,
        &dur,
        &minfreq,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Waveguide *self = (Waveguide *)type->tp_alloc(type, 0);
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
    asig_status status = asig_waveguide_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        minfreq,
        NULL
    );
    if (delay_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Waveguide_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (dur)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDur", dur);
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

static PyObject *Waveguide_getServer(Waveguide *self)
{
    GET_SERVER
}

static PyObject *Waveguide_getStream(Waveguide *self)
{
    GET_STREAM
}

static PyObject *Waveguide_setMul(Waveguide *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Waveguide_setAdd(Waveguide *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Waveguide_setSub(Waveguide *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Waveguide_setDiv(Waveguide *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Waveguide_play(Waveguide *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Waveguide_out(Waveguide *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Waveguide_stop(Waveguide *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Waveguide_multiply(Waveguide *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Waveguide_inplace_multiply(Waveguide *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Waveguide_add(Waveguide *self, PyObject *arg)
{
    ADD
}

static PyObject *Waveguide_inplace_add(Waveguide *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Waveguide_sub(Waveguide *self, PyObject *arg)
{
    SUB
}

static PyObject *Waveguide_inplace_sub(Waveguide *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Waveguide_div(Waveguide *self, PyObject *arg)
{
    DIV
}

static PyObject *Waveguide_inplace_div(Waveguide *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Waveguide_getMulAttribute(Waveguide *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Waveguide_setMulAttribute(Waveguide *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Waveguide_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Waveguide_getAddAttribute(Waveguide *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Waveguide_setAddAttribute(Waveguide *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Waveguide_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Waveguide_getInputAttribute(Waveguide *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int Waveguide_setInputAttribute(Waveguide *self, PyObject *value, void *closure)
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

    if (asig_waveguide_set_input(&self->dsp, stream->core) != ASIG_OK)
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

static void Waveguide_applyFreq(void *context, double value, const asig_stream *source)
{
    asig_waveguide *self = context;
    asig_status status;
    if (source)
    {
        status = asig_waveguide_set_freq_stream(self, source);
    }
    else
    {
        status = asig_waveguide_set_freq(self, value);
    }

    delay_status(status);
}

static PyObject *Waveguide_setFreq(Waveguide *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, Waveguide_applyFreq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Waveguide_getFreqAttribute(Waveguide *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int Waveguide_setFreqAttribute(Waveguide *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = Waveguide_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Waveguide_applyDur(void *context, double value, const asig_stream *source)
{
    asig_waveguide *self = context;
    asig_status status;
    if (source)
    {
        status = asig_waveguide_set_dur_stream(self, source);
    }
    else
    {
        status = asig_waveguide_set_dur(self, value);
    }

    delay_status(status);
}

static PyObject *Waveguide_setDur(Waveguide *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->dur, Waveguide_applyDur, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Waveguide_getDurAttribute(Waveguide *self, void *closure)
{
    return Asig_GetParameter(&self->dur, self->dsp.dur);
}

static int Waveguide_setDurAttribute(Waveguide *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete dur.");

        return -1;
    }

    PyObject *result = Waveguide_setDur(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Waveguide_reset(Waveguide *self)
{
    asig_waveguide_reset(&self->dsp);

    Py_RETURN_NONE;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef Waveguide_getset[] =
{
    {"freq", (getter)Waveguide_getFreqAttribute, (setter)Waveguide_setFreqAttribute, NULL, NULL},
    {"dur", (getter)Waveguide_getDurAttribute, (setter)Waveguide_setDurAttribute, NULL, NULL},

    {"input", (getter)Waveguide_getInputAttribute, (setter)Waveguide_setInputAttribute, NULL, NULL},
    {"mul", (getter)Waveguide_getMulAttribute, (setter)Waveguide_setMulAttribute, NULL, NULL},
    {"add", (getter)Waveguide_getAddAttribute, (setter)Waveguide_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Delay PyMemberDef declarations. */
static PyMemberDef Waveguide_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Waveguide, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Waveguide, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Delay PyMethodDef declarations. */
static PyMethodDef Waveguide_methods[] =
{
    {"getServer", (PyCFunction)Waveguide_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Waveguide_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Waveguide_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Waveguide_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Waveguide_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"reset", (PyCFunction)Waveguide_reset, METH_NOARGS, "Reset the delay line."},
    {"setFreq", (PyCFunction)Waveguide_setFreq, METH_O, "Sets freq time in seconds."},
    {"setDur", (PyCFunction)Waveguide_setDur, METH_O, "Sets dur value between 0 -> 1."},
    {"setMul", (PyCFunction)Waveguide_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Waveguide_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Waveguide_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Waveguide_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Delay PyType_Slot declarations. */
static PyType_Slot WaveguideType_slots[] =
{
    {Py_tp_dealloc, Waveguide_dealloc},
    {Py_tp_doc, "Waveguide objects. Waveguide signal by x samples."},
    {Py_tp_traverse, Waveguide_traverse},
    {Py_tp_clear, Waveguide_clear},
    {Py_tp_methods, Waveguide_methods},
    {Py_tp_members, Waveguide_members},
    {Py_tp_getset, Waveguide_getset},
    {Py_nb_add, Waveguide_add},
    {Py_nb_subtract, Waveguide_sub},
    {Py_nb_multiply, Waveguide_multiply},
    {Py_nb_true_divide, Waveguide_div},
    {Py_nb_inplace_add, Waveguide_inplace_add},
    {Py_nb_inplace_subtract, Waveguide_inplace_sub},
    {Py_nb_inplace_multiply, Waveguide_inplace_multiply},
    {Py_nb_inplace_true_divide, Waveguide_inplace_div},
    {Py_tp_new, Waveguide_new},
    {0, NULL}
};

/* Delay PyType_Spec declarations. */
static PyType_Spec WaveguideType_spec =
{
    "_pyo.Waveguide_base",
    sizeof(Waveguide),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    WaveguideType_slots
};

PyTypeObject *PyoCreateWaveguideType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &WaveguideType_spec, NULL);
}

/* Python source references and owned native allpass_wg processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter freq;
    AsigParameter feed;
    AsigParameter detune;
    asig_allpass_wg dsp;
} AllpassWG;

static void AllpassWG_compute_next_data_frame(AllpassWG *self)
{
    asig_allpass_wg_process(&self->dsp);
}

static int AllpassWG_traverse(AllpassWG *self, visitproc visit, void *arg)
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
    Py_VISIT(self->feed.object);
    Py_VISIT(self->feed.stream);
    Py_VISIT(self->detune.object);
    Py_VISIT(self->detune.stream);

    return 0;
}

static int AllpassWG_clear(AllpassWG *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_allpass_wg_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->feed);
    Asig_ClearParameter(&self->detune);

    return 0;
}

static void AllpassWG_dealloc(AllpassWG *self)
{
    pyo_GC_UNTRACK(self);
    AllpassWG_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *AllpassWG_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *freq = NULL;
    PyObject *feed = NULL;
    PyObject *detune = NULL;
    double minfreq = 20;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq", "feed", "detune", "minfreq", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOdOO",
        keywords,
        &input,
        &freq,
        &feed,
        &detune,
        &minfreq,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    AllpassWG *self = (AllpassWG *)type->tp_alloc(type, 0);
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
    asig_status status = asig_allpass_wg_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        minfreq,
        NULL
    );
    if (delay_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(AllpassWG_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (feed)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFeed", feed);
    }

    if (detune)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDetune", detune);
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

static PyObject *AllpassWG_getServer(AllpassWG *self)
{
    GET_SERVER
}

static PyObject *AllpassWG_getStream(AllpassWG *self)
{
    GET_STREAM
}

static PyObject *AllpassWG_setMul(AllpassWG *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *AllpassWG_setAdd(AllpassWG *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *AllpassWG_setSub(AllpassWG *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *AllpassWG_setDiv(AllpassWG *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *AllpassWG_play(AllpassWG *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *AllpassWG_out(AllpassWG *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *AllpassWG_stop(AllpassWG *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *AllpassWG_multiply(AllpassWG *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *AllpassWG_inplace_multiply(AllpassWG *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *AllpassWG_add(AllpassWG *self, PyObject *arg)
{
    ADD
}

static PyObject *AllpassWG_inplace_add(AllpassWG *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *AllpassWG_sub(AllpassWG *self, PyObject *arg)
{
    SUB
}

static PyObject *AllpassWG_inplace_sub(AllpassWG *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *AllpassWG_div(AllpassWG *self, PyObject *arg)
{
    DIV
}

static PyObject *AllpassWG_inplace_div(AllpassWG *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *AllpassWG_getMulAttribute(AllpassWG *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int AllpassWG_setMulAttribute(AllpassWG *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = AllpassWG_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *AllpassWG_getAddAttribute(AllpassWG *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int AllpassWG_setAddAttribute(AllpassWG *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = AllpassWG_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *AllpassWG_getInputAttribute(AllpassWG *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int AllpassWG_setInputAttribute(AllpassWG *self, PyObject *value, void *closure)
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

    if (asig_allpass_wg_set_input(&self->dsp, stream->core) != ASIG_OK)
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

static void AllpassWG_applyFreq(void *context, double value, const asig_stream *source)
{
    asig_allpass_wg *self = context;
    asig_status status;
    if (source)
    {
        status = asig_allpass_wg_set_freq_stream(self, source);
    }
    else
    {
        status = asig_allpass_wg_set_freq(self, value);
    }

    delay_status(status);
}

static PyObject *AllpassWG_setFreq(AllpassWG *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, AllpassWG_applyFreq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *AllpassWG_getFreqAttribute(AllpassWG *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int AllpassWG_setFreqAttribute(AllpassWG *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = AllpassWG_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void AllpassWG_applyFeed(void *context, double value, const asig_stream *source)
{
    asig_allpass_wg *self = context;
    asig_status status;
    if (source)
    {
        status = asig_allpass_wg_set_feed_stream(self, source);
    }
    else
    {
        status = asig_allpass_wg_set_feed(self, value);
    }

    delay_status(status);
}

static PyObject *AllpassWG_setFeed(AllpassWG *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->feed, AllpassWG_applyFeed, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *AllpassWG_getFeedAttribute(AllpassWG *self, void *closure)
{
    return Asig_GetParameter(&self->feed, self->dsp.feed);
}

static int AllpassWG_setFeedAttribute(AllpassWG *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete feed.");

        return -1;
    }

    PyObject *result = AllpassWG_setFeed(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void AllpassWG_applyDetune(void *context, double value, const asig_stream *source)
{
    asig_allpass_wg *self = context;
    asig_status status;
    if (source)
    {
        status = asig_allpass_wg_set_detune_stream(self, source);
    }
    else
    {
        status = asig_allpass_wg_set_detune(self, value);
    }

    delay_status(status);
}

static PyObject *AllpassWG_setDetune(AllpassWG *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->detune, AllpassWG_applyDetune, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *AllpassWG_getDetuneAttribute(AllpassWG *self, void *closure)
{
    return Asig_GetParameter(&self->detune, self->dsp.detune);
}

static int AllpassWG_setDetuneAttribute(AllpassWG *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete detune.");

        return -1;
    }

    PyObject *result = AllpassWG_setDetune(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *AllpassWG_reset(AllpassWG *self)
{
    asig_allpass_wg_reset(&self->dsp);

    Py_RETURN_NONE;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef AllpassWG_getset[] =
{
    {"freq", (getter)AllpassWG_getFreqAttribute, (setter)AllpassWG_setFreqAttribute, NULL, NULL},
    {"feed", (getter)AllpassWG_getFeedAttribute, (setter)AllpassWG_setFeedAttribute, NULL, NULL},
    {"detune", (getter)AllpassWG_getDetuneAttribute, (setter)AllpassWG_setDetuneAttribute, NULL, NULL},

    {"input", (getter)AllpassWG_getInputAttribute, (setter)AllpassWG_setInputAttribute, NULL, NULL},
    {"mul", (getter)AllpassWG_getMulAttribute, (setter)AllpassWG_setMulAttribute, NULL, NULL},
    {"add", (getter)AllpassWG_getAddAttribute, (setter)AllpassWG_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Delay PyMemberDef declarations. */
static PyMemberDef AllpassWG_members[] =
{
    {"server", T_OBJECT_EX, offsetof(AllpassWG, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(AllpassWG, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Delay PyMethodDef declarations. */
static PyMethodDef AllpassWG_methods[] =
{
    {"getServer", (PyCFunction)AllpassWG_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)AllpassWG_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)AllpassWG_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)AllpassWG_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)AllpassWG_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"reset", (PyCFunction)AllpassWG_reset, METH_NOARGS, "Reset the delay line."},
    {"setFreq", (PyCFunction)AllpassWG_setFreq, METH_O, "Sets freq time in seconds."},
    {"setFeed", (PyCFunction)AllpassWG_setFeed, METH_O, "Sets feed value between 0 -> 1."},
    {"setDetune", (PyCFunction)AllpassWG_setDetune, METH_O, "Sets detune value between 0 -> 1."},
    {"setMul", (PyCFunction)AllpassWG_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)AllpassWG_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)AllpassWG_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)AllpassWG_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Delay PyType_Slot declarations. */
static PyType_Slot AllpassWGType_slots[] =
{
    {Py_tp_dealloc, AllpassWG_dealloc},
    {Py_tp_doc, "AllpassWG objects. Waveguide model with builtin allpass circuit to detune resonance frequencies."},
    {Py_tp_traverse, AllpassWG_traverse},
    {Py_tp_clear, AllpassWG_clear},
    {Py_tp_methods, AllpassWG_methods},
    {Py_tp_members, AllpassWG_members},
    {Py_tp_getset, AllpassWG_getset},
    {Py_nb_add, AllpassWG_add},
    {Py_nb_subtract, AllpassWG_sub},
    {Py_nb_multiply, AllpassWG_multiply},
    {Py_nb_true_divide, AllpassWG_div},
    {Py_nb_inplace_add, AllpassWG_inplace_add},
    {Py_nb_inplace_subtract, AllpassWG_inplace_sub},
    {Py_nb_inplace_multiply, AllpassWG_inplace_multiply},
    {Py_nb_inplace_true_divide, AllpassWG_inplace_div},
    {Py_tp_new, AllpassWG_new},
    {0, NULL}
};

/* Delay PyType_Spec declarations. */
static PyType_Spec AllpassWGType_spec =
{
    "_pyo.AllpassWG_base",
    sizeof(AllpassWG),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    AllpassWGType_slots
};

PyTypeObject *PyoCreateAllpassWGType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &AllpassWGType_spec, NULL);
}

/* Python source references and owned native delay1 processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_delay1 dsp;
} Delay1;

static void Delay1_compute_next_data_frame(Delay1 *self)
{
    asig_delay1_process(&self->dsp);
}

static int Delay1_traverse(Delay1 *self, visitproc visit, void *arg)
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

static int Delay1_clear(Delay1 *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_delay1_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);


    return 0;
}

static void Delay1_dealloc(Delay1 *self)
{
    pyo_GC_UNTRACK(self);
    Delay1_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Delay1_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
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

    Delay1 *self = (Delay1 *)type->tp_alloc(type, 0);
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
    asig_status status = asig_delay1_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        NULL
    );
    if (delay_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Delay1_compute_next_data_frame));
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

static PyObject *Delay1_getServer(Delay1 *self)
{
    GET_SERVER
}

static PyObject *Delay1_getStream(Delay1 *self)
{
    GET_STREAM
}

static PyObject *Delay1_setMul(Delay1 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Delay1_setAdd(Delay1 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Delay1_setSub(Delay1 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Delay1_setDiv(Delay1 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Delay1_play(Delay1 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Delay1_out(Delay1 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Delay1_stop(Delay1 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Delay1_multiply(Delay1 *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Delay1_inplace_multiply(Delay1 *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Delay1_add(Delay1 *self, PyObject *arg)
{
    ADD
}

static PyObject *Delay1_inplace_add(Delay1 *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Delay1_sub(Delay1 *self, PyObject *arg)
{
    SUB
}

static PyObject *Delay1_inplace_sub(Delay1 *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Delay1_div(Delay1 *self, PyObject *arg)
{
    DIV
}

static PyObject *Delay1_inplace_div(Delay1 *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Delay1_getMulAttribute(Delay1 *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Delay1_setMulAttribute(Delay1 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Delay1_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Delay1_getAddAttribute(Delay1 *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Delay1_setAddAttribute(Delay1 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Delay1_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Delay1_getInputAttribute(Delay1 *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int Delay1_setInputAttribute(Delay1 *self, PyObject *value, void *closure)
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

    if (asig_delay1_set_input(&self->dsp, stream->core) != ASIG_OK)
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
static PyGetSetDef Delay1_getset[] =
{

    {"input", (getter)Delay1_getInputAttribute, (setter)Delay1_setInputAttribute, NULL, NULL},
    {"mul", (getter)Delay1_getMulAttribute, (setter)Delay1_setMulAttribute, NULL, NULL},
    {"add", (getter)Delay1_getAddAttribute, (setter)Delay1_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Delay PyMemberDef declarations. */
static PyMemberDef Delay1_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Delay1, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Delay1, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Delay PyMethodDef declarations. */
static PyMethodDef Delay1_methods[] =
{
    {"getServer", (PyCFunction)Delay1_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Delay1_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Delay1_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Delay1_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Delay1_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)Delay1_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Delay1_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Delay1_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Delay1_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Delay PyType_Slot declarations. */
static PyType_Slot Delay1Type_slots[] =
{
    {Py_tp_dealloc, Delay1_dealloc},
    {Py_tp_doc, "Delay1 objects. Delays a signal by one sample."},
    {Py_tp_traverse, Delay1_traverse},
    {Py_tp_clear, Delay1_clear},
    {Py_tp_methods, Delay1_methods},
    {Py_tp_members, Delay1_members},
    {Py_tp_getset, Delay1_getset},
    {Py_nb_add, Delay1_add},
    {Py_nb_subtract, Delay1_sub},
    {Py_nb_multiply, Delay1_multiply},
    {Py_nb_true_divide, Delay1_div},
    {Py_nb_inplace_add, Delay1_inplace_add},
    {Py_nb_inplace_subtract, Delay1_inplace_sub},
    {Py_nb_inplace_multiply, Delay1_inplace_multiply},
    {Py_nb_inplace_true_divide, Delay1_inplace_div},
    {Py_tp_new, Delay1_new},
    {0, NULL}
};

/* Delay PyType_Spec declarations. */
static PyType_Spec Delay1Type_spec =
{
    "_pyo.Delay1_base",
    sizeof(Delay1),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    Delay1Type_slots
};

PyTypeObject *PyoCreateDelay1Type(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &Delay1Type_spec, NULL);
}

/* Python source references and owned native smooth_delay processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter delay;
    AsigParameter feedback;
    asig_smooth_delay dsp;
} SmoothDelay;

static void SmoothDelay_compute_next_data_frame(SmoothDelay *self)
{
    asig_smooth_delay_process(&self->dsp);
}

static int SmoothDelay_traverse(SmoothDelay *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->delay.object);
    Py_VISIT(self->delay.stream);
    Py_VISIT(self->feedback.object);
    Py_VISIT(self->feedback.stream);

    return 0;
}

static int SmoothDelay_clear(SmoothDelay *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_smooth_delay_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->delay);
    Asig_ClearParameter(&self->feedback);

    return 0;
}

static void SmoothDelay_dealloc(SmoothDelay *self)
{
    pyo_GC_UNTRACK(self);
    SmoothDelay_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *SmoothDelay_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *delay = NULL;
    PyObject *feedback = NULL;
    double crossfade = .05;
    double maxdelay = 1;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "delay", "feedback", "crossfade", "maxdelay", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOddOO",
        keywords,
        &input,
        &delay,
        &feedback,
        &crossfade,
        &maxdelay,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    SmoothDelay *self = (SmoothDelay *)type->tp_alloc(type, 0);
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
    asig_status status = asig_smooth_delay_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        crossfade,
        maxdelay,
        NULL
    );
    if (delay_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(SmoothDelay_compute_next_data_frame));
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

static PyObject *SmoothDelay_getServer(SmoothDelay *self)
{
    GET_SERVER
}

static PyObject *SmoothDelay_getStream(SmoothDelay *self)
{
    GET_STREAM
}

static PyObject *SmoothDelay_setMul(SmoothDelay *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *SmoothDelay_setAdd(SmoothDelay *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SmoothDelay_setSub(SmoothDelay *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SmoothDelay_setDiv(SmoothDelay *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *SmoothDelay_play(SmoothDelay *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *SmoothDelay_out(SmoothDelay *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *SmoothDelay_stop(SmoothDelay *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *SmoothDelay_multiply(SmoothDelay *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *SmoothDelay_inplace_multiply(SmoothDelay *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *SmoothDelay_add(SmoothDelay *self, PyObject *arg)
{
    ADD
}

static PyObject *SmoothDelay_inplace_add(SmoothDelay *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *SmoothDelay_sub(SmoothDelay *self, PyObject *arg)
{
    SUB
}

static PyObject *SmoothDelay_inplace_sub(SmoothDelay *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *SmoothDelay_div(SmoothDelay *self, PyObject *arg)
{
    DIV
}

static PyObject *SmoothDelay_inplace_div(SmoothDelay *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *SmoothDelay_getMulAttribute(SmoothDelay *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int SmoothDelay_setMulAttribute(SmoothDelay *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = SmoothDelay_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SmoothDelay_getAddAttribute(SmoothDelay *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int SmoothDelay_setAddAttribute(SmoothDelay *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = SmoothDelay_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SmoothDelay_getInputAttribute(SmoothDelay *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int SmoothDelay_setInputAttribute(SmoothDelay *self, PyObject *value, void *closure)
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

    if (asig_smooth_delay_set_input(&self->dsp, stream->core) != ASIG_OK)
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

static void SmoothDelay_applyDelay(void *context, double value, const asig_stream *source)
{
    asig_smooth_delay *self = context;
    asig_status status;
    if (source)
    {
        status = asig_smooth_delay_set_delay_stream(self, source);
    }
    else
    {
        status = asig_smooth_delay_set_delay(self, value);
    }

    delay_status(status);
}

static PyObject *SmoothDelay_setDelay(SmoothDelay *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->delay, SmoothDelay_applyDelay, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *SmoothDelay_getDelayAttribute(SmoothDelay *self, void *closure)
{
    return Asig_GetParameter(&self->delay, self->dsp.delay);
}

static int SmoothDelay_setDelayAttribute(SmoothDelay *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete delay.");

        return -1;
    }

    PyObject *result = SmoothDelay_setDelay(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void SmoothDelay_applyFeedback(void *context, double value, const asig_stream *source)
{
    asig_smooth_delay *self = context;
    asig_status status;
    if (source)
    {
        status = asig_smooth_delay_set_feedback_stream(self, source);
    }
    else
    {
        status = asig_smooth_delay_set_feedback(self, value);
    }

    delay_status(status);
}

static PyObject *SmoothDelay_setFeedback(SmoothDelay *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->feedback, SmoothDelay_applyFeedback, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *SmoothDelay_getFeedbackAttribute(SmoothDelay *self, void *closure)
{
    return Asig_GetParameter(&self->feedback, self->dsp.feedback);
}

static int SmoothDelay_setFeedbackAttribute(SmoothDelay *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete feedback.");

        return -1;
    }

    PyObject *result = SmoothDelay_setFeedback(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SmoothDelay_reset(SmoothDelay *self)
{
    asig_smooth_delay_reset(&self->dsp);

    Py_RETURN_NONE;
}

static PyObject *SmoothDelay_setCrossfade(SmoothDelay *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || delay_status(asig_smooth_delay_set_crossfade(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef SmoothDelay_getset[] =
{
    {"delay", (getter)SmoothDelay_getDelayAttribute, (setter)SmoothDelay_setDelayAttribute, NULL, NULL},
    {"feedback", (getter)SmoothDelay_getFeedbackAttribute, (setter)SmoothDelay_setFeedbackAttribute, NULL, NULL},

    {"input", (getter)SmoothDelay_getInputAttribute, (setter)SmoothDelay_setInputAttribute, NULL, NULL},
    {"mul", (getter)SmoothDelay_getMulAttribute, (setter)SmoothDelay_setMulAttribute, NULL, NULL},
    {"add", (getter)SmoothDelay_getAddAttribute, (setter)SmoothDelay_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Delay PyMemberDef declarations. */
static PyMemberDef SmoothDelay_members[] =
{
    {"server", T_OBJECT_EX, offsetof(SmoothDelay, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(SmoothDelay, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Delay PyMethodDef declarations. */
static PyMethodDef SmoothDelay_methods[] =
{
    {"getServer", (PyCFunction)SmoothDelay_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)SmoothDelay_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)SmoothDelay_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)SmoothDelay_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)SmoothDelay_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setDelay", (PyCFunction)SmoothDelay_setDelay, METH_O, "Sets delay time in seconds."},
    {"setFeedback", (PyCFunction)SmoothDelay_setFeedback, METH_O, "Sets feedback value between 0 -> 1."},
    {"setCrossfade", (PyCFunction)SmoothDelay_setCrossfade, METH_O, "Sets crossfade time."},
    {"reset", (PyCFunction)SmoothDelay_reset, METH_NOARGS, "Resets the memory buffer to zeros."},
    {"setMul", (PyCFunction)SmoothDelay_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)SmoothDelay_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)SmoothDelay_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)SmoothDelay_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Delay PyType_Slot declarations. */
static PyType_Slot SmoothDelayType_slots[] =
{
    {Py_tp_dealloc, SmoothDelay_dealloc},
    {Py_tp_doc, "SmoothDelay objects. Delay signal by x samples."},
    {Py_tp_traverse, SmoothDelay_traverse},
    {Py_tp_clear, SmoothDelay_clear},
    {Py_tp_methods, SmoothDelay_methods},
    {Py_tp_members, SmoothDelay_members},
    {Py_tp_getset, SmoothDelay_getset},
    {Py_nb_add, SmoothDelay_add},
    {Py_nb_subtract, SmoothDelay_sub},
    {Py_nb_multiply, SmoothDelay_multiply},
    {Py_nb_true_divide, SmoothDelay_div},
    {Py_nb_inplace_add, SmoothDelay_inplace_add},
    {Py_nb_inplace_subtract, SmoothDelay_inplace_sub},
    {Py_nb_inplace_multiply, SmoothDelay_inplace_multiply},
    {Py_nb_inplace_true_divide, SmoothDelay_inplace_div},
    {Py_tp_new, SmoothDelay_new},
    {0, NULL}
};

/* Delay PyType_Spec declarations. */
static PyType_Spec SmoothDelayType_spec =
{
    "_pyo.SmoothDelay_base",
    sizeof(SmoothDelay),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    SmoothDelayType_slots
};

PyTypeObject *PyoCreateSmoothDelayType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SmoothDelayType_spec, NULL);
}
