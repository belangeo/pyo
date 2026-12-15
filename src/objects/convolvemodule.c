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

#include <limits.h>
#include "structmember.h"
#include "pyomodule.h"
#include "streammodule.h"
#include "servermodule.h"
#include "dummymodule.h"
#include "tablemodule.h"

#include "asigmodule.h"

/* Convert native preparation and connection status into a binding exception. */
static int convolve_status(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid convolution configuration or connection.");
    }

    return -1;
}

/* Python source references and owned native convolve processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    TableStream *table;
    asig_convolve dsp;
} Convolve;

static void Convolve_compute_next_data_frame(Convolve *self)
{
    asig_convolve_process(&self->dsp);
}

static int Convolve_traverse(Convolve *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);

    Py_VISIT(self->table);

    return 0;
}

static int Convolve_clear(Convolve *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_convolve_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);

    Py_CLEAR(self->table);

    return 0;
}

static void Convolve_dealloc(Convolve *self)
{
    pyo_GC_UNTRACK(self);
    Convolve_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Convolve_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *table;
    int size = 0;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "table", "size", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OOi|OO",
        keywords,
        &input,
        &table,
        &size,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Convolve *self = (Convolve *)type->tp_alloc(type, 0);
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
    self->table = Asig_GetTable(table);
    if (!self->table)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_convolve_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        self->table->core,
        size,
        NULL
    );
    if (convolve_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Convolve_compute_next_data_frame));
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

static PyObject *Convolve_getServer(Convolve *self)
{
    GET_SERVER
}

static PyObject *Convolve_getStream(Convolve *self)
{
    GET_STREAM
}

static PyObject *Convolve_setMul(Convolve *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Convolve_setAdd(Convolve *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Convolve_setSub(Convolve *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Convolve_setDiv(Convolve *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Convolve_play(Convolve *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Convolve_out(Convolve *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Convolve_stop(Convolve *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Convolve_multiply(Convolve *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Convolve_inplace_multiply(Convolve *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Convolve_add(Convolve *self, PyObject *arg)
{
    ADD
}

static PyObject *Convolve_inplace_add(Convolve *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Convolve_sub(Convolve *self, PyObject *arg)
{
    SUB
}

static PyObject *Convolve_inplace_sub(Convolve *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Convolve_div(Convolve *self, PyObject *arg)
{
    DIV
}

static PyObject *Convolve_inplace_div(Convolve *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Convolve_getMulAttribute(Convolve *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Convolve_setMulAttribute(Convolve *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Convolve_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Convolve_getAddAttribute(Convolve *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Convolve_setAddAttribute(Convolve *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Convolve_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Convolve_getInputAttribute(Convolve *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int Convolve_setInputAttribute(Convolve *self, PyObject *value, void *closure)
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

    if (asig_convolve_set_input(&self->dsp, stream->core) != ASIG_OK)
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

static PyObject *Convolve_getTable(Convolve *self)
{
    return Py_NewRef(self->table);
}

static PyObject *Convolve_setTable(Convolve *self, PyObject *arg)
{
    TableStream *next = Asig_GetTable(arg);
    if (!next)
    {
        return NULL;
    }

    if (convolve_status(asig_convolve_set_table(&self->dsp, next->core)) < 0)
    {
        Py_DECREF(next);

        return NULL;
    }

    Py_XSETREF(self->table, next);

    Py_RETURN_NONE;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef Convolve_getset[] =
{

    {"input", (getter)Convolve_getInputAttribute, (setter)Convolve_setInputAttribute, NULL, NULL},
    {"mul", (getter)Convolve_getMulAttribute, (setter)Convolve_setMulAttribute, NULL, NULL},
    {"add", (getter)Convolve_getAddAttribute, (setter)Convolve_setAddAttribute, NULL, NULL},
    {NULL}
};

/* FIR PyMemberDef declarations. */
static PyMemberDef Convolve_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Convolve, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Convolve, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* FIR PyMethodDef declarations. */
static PyMethodDef Convolve_methods[] =
{
    {"getTable", (PyCFunction)Convolve_getTable, METH_NOARGS, "Returns impulse response table object."},
    {"getServer", (PyCFunction)Convolve_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Convolve_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Convolve_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Convolve_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Convolve_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setTable", (PyCFunction)Convolve_setTable, METH_O, "Sets inpulse response table."},
    {"setMul", (PyCFunction)Convolve_setMul, METH_O, "Sets mul factor."},
    {"setAdd", (PyCFunction)Convolve_setAdd, METH_O, "Sets add factor."},
    {"setSub", (PyCFunction)Convolve_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Convolve_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* FIR PyType_Slot declarations. */
static PyType_Slot ConvolveType_slots[] =
{
    {Py_tp_dealloc, Convolve_dealloc},
    {Py_tp_doc, "Convolve objects. Implements a circular convolution."},
    {Py_tp_traverse, Convolve_traverse},
    {Py_tp_clear, Convolve_clear},
    {Py_tp_methods, Convolve_methods},
    {Py_tp_members, Convolve_members},
    {Py_tp_getset, Convolve_getset},
    {Py_nb_add, Convolve_add},
    {Py_nb_subtract, Convolve_sub},
    {Py_nb_multiply, Convolve_multiply},
    {Py_nb_true_divide, Convolve_div},
    {Py_nb_inplace_add, Convolve_inplace_add},
    {Py_nb_inplace_subtract, Convolve_inplace_sub},
    {Py_nb_inplace_multiply, Convolve_inplace_multiply},
    {Py_nb_inplace_true_divide, Convolve_inplace_div},
    {Py_tp_new, Convolve_new},
    {0, NULL}
};

/* FIR PyType_Spec declarations. */
static PyType_Spec ConvolveType_spec =
{
    "_pyo.Convolve_base",
    sizeof(Convolve),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    ConvolveType_slots
};

PyTypeObject *PyoCreateConvolveType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ConvolveType_spec, NULL);
}

/* Python source references and owned native ir_win_sinc processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter freq;
    AsigParameter bandwidth;
    asig_ir_win_sinc dsp;
} IRWinSinc;

static void IRWinSinc_compute_next_data_frame(IRWinSinc *self)
{
    asig_ir_win_sinc_process(&self->dsp);
}

static int IRWinSinc_traverse(IRWinSinc *self, visitproc visit, void *arg)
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
    Py_VISIT(self->bandwidth.object);
    Py_VISIT(self->bandwidth.stream);

    return 0;
}

static int IRWinSinc_clear(IRWinSinc *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_ir_win_sinc_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->bandwidth);

    return 0;
}

static void IRWinSinc_dealloc(IRWinSinc *self)
{
    pyo_GC_UNTRACK(self);
    IRWinSinc_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *IRWinSinc_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *freq = NULL;
    PyObject *bandwidth = NULL;
    int filter_type = 0;
    int order = 256;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq", "bw", "type", "order", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOiiOO",
        keywords,
        &input,
        &freq,
        &bandwidth,
        &filter_type,
        &order,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    IRWinSinc *self = (IRWinSinc *)type->tp_alloc(type, 0);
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
    asig_status status = asig_ir_win_sinc_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        order,
        filter_type,
        NULL
    );
    if (convolve_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(IRWinSinc_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (bandwidth)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setBandwidth", bandwidth);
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

static PyObject *IRWinSinc_getServer(IRWinSinc *self)
{
    GET_SERVER
}

static PyObject *IRWinSinc_getStream(IRWinSinc *self)
{
    GET_STREAM
}

static PyObject *IRWinSinc_setMul(IRWinSinc *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *IRWinSinc_setAdd(IRWinSinc *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *IRWinSinc_setSub(IRWinSinc *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *IRWinSinc_setDiv(IRWinSinc *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *IRWinSinc_play(IRWinSinc *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *IRWinSinc_out(IRWinSinc *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *IRWinSinc_stop(IRWinSinc *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *IRWinSinc_multiply(IRWinSinc *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *IRWinSinc_inplace_multiply(IRWinSinc *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *IRWinSinc_add(IRWinSinc *self, PyObject *arg)
{
    ADD
}

static PyObject *IRWinSinc_inplace_add(IRWinSinc *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *IRWinSinc_sub(IRWinSinc *self, PyObject *arg)
{
    SUB
}

static PyObject *IRWinSinc_inplace_sub(IRWinSinc *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *IRWinSinc_div(IRWinSinc *self, PyObject *arg)
{
    DIV
}

static PyObject *IRWinSinc_inplace_div(IRWinSinc *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *IRWinSinc_getMulAttribute(IRWinSinc *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int IRWinSinc_setMulAttribute(IRWinSinc *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = IRWinSinc_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *IRWinSinc_getAddAttribute(IRWinSinc *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int IRWinSinc_setAddAttribute(IRWinSinc *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = IRWinSinc_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *IRWinSinc_getInputAttribute(IRWinSinc *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int IRWinSinc_setInputAttribute(IRWinSinc *self, PyObject *value, void *closure)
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

    if (asig_ir_win_sinc_set_input(&self->dsp, stream->core) != ASIG_OK)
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

static void IRWinSinc_applyFreq(void *context, double value, const asig_stream *source)
{
    asig_ir_win_sinc *self = context;
    asig_status status;
    if (source)
    {
        status = asig_ir_win_sinc_set_freq_stream(self, source);
    }
    else
    {
        status = asig_ir_win_sinc_set_freq(self, value);
    }

    convolve_status(status);
}

static PyObject *IRWinSinc_setFreq(IRWinSinc *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, IRWinSinc_applyFreq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *IRWinSinc_getFreqAttribute(IRWinSinc *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int IRWinSinc_setFreqAttribute(IRWinSinc *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = IRWinSinc_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void IRWinSinc_applyBandwidth(void *context, double value, const asig_stream *source)
{
    asig_ir_win_sinc *self = context;
    asig_status status;
    if (source)
    {
        status = asig_ir_win_sinc_set_bandwidth_stream(self, source);
    }
    else
    {
        status = asig_ir_win_sinc_set_bandwidth(self, value);
    }

    convolve_status(status);
}

static PyObject *IRWinSinc_setBandwidth(IRWinSinc *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->bandwidth, IRWinSinc_applyBandwidth, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *IRWinSinc_getBandwidthAttribute(IRWinSinc *self, void *closure)
{
    return Asig_GetParameter(&self->bandwidth, self->dsp.bandwidth);
}

static int IRWinSinc_setBandwidthAttribute(IRWinSinc *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete bandwidth.");

        return -1;
    }

    PyObject *result = IRWinSinc_setBandwidth(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *IRWinSinc_setType(IRWinSinc *self, PyObject *arg)
{
    if (PyLong_Check(arg))
    {
        long value = PyLong_AsLong(arg);
        if (PyErr_Occurred())
        {
            return NULL;
        }

        if (value < INT_MIN || value > INT_MAX)
        {
            PyErr_SetString(PyExc_OverflowError, "Filter type does not fit a C integer.");

            return NULL;
        }

        if (convolve_status(asig_ir_win_sinc_set_type(&self->dsp, (int)value)) < 0)
        {
            return NULL;
        }
    }

    Py_RETURN_NONE;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef IRWinSinc_getset[] =
{
    {"freq", (getter)IRWinSinc_getFreqAttribute, (setter)IRWinSinc_setFreqAttribute, NULL, NULL},
    {"bandwidth", (getter)IRWinSinc_getBandwidthAttribute, (setter)IRWinSinc_setBandwidthAttribute, NULL, NULL},

    {"input", (getter)IRWinSinc_getInputAttribute, (setter)IRWinSinc_setInputAttribute, NULL, NULL},
    {"mul", (getter)IRWinSinc_getMulAttribute, (setter)IRWinSinc_setMulAttribute, NULL, NULL},
    {"add", (getter)IRWinSinc_getAddAttribute, (setter)IRWinSinc_setAddAttribute, NULL, NULL},
    {NULL}
};

/* FIR PyMemberDef declarations. */
static PyMemberDef IRWinSinc_members[] =
{
    {"server", T_OBJECT_EX, offsetof(IRWinSinc, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(IRWinSinc, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* FIR PyMethodDef declarations. */
static PyMethodDef IRWinSinc_methods[] =
{
    {"getServer", (PyCFunction)IRWinSinc_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)IRWinSinc_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)IRWinSinc_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)IRWinSinc_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)IRWinSinc_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setFreq", (PyCFunction)IRWinSinc_setFreq, METH_O, "Sets center/cutoff frequency."},
    {"setBandwidth", (PyCFunction)IRWinSinc_setBandwidth, METH_O, "Sets bandwidth in Hz."},
    {"setType", (PyCFunction)IRWinSinc_setType, METH_O, "Sets filter type factor."},
    {"setMul", (PyCFunction)IRWinSinc_setMul, METH_O, "Sets mul factor."},
    {"setAdd", (PyCFunction)IRWinSinc_setAdd, METH_O, "Sets add factor."},
    {"setSub", (PyCFunction)IRWinSinc_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)IRWinSinc_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* FIR PyType_Slot declarations. */
static PyType_Slot IRWinSincType_slots[] =
{
    {Py_tp_dealloc, IRWinSinc_dealloc},
    {Py_tp_doc, "IRWinSinc objects. Windowed-sinc filter."},
    {Py_tp_traverse, IRWinSinc_traverse},
    {Py_tp_clear, IRWinSinc_clear},
    {Py_tp_methods, IRWinSinc_methods},
    {Py_tp_members, IRWinSinc_members},
    {Py_tp_getset, IRWinSinc_getset},
    {Py_nb_add, IRWinSinc_add},
    {Py_nb_subtract, IRWinSinc_sub},
    {Py_nb_multiply, IRWinSinc_multiply},
    {Py_nb_true_divide, IRWinSinc_div},
    {Py_nb_inplace_add, IRWinSinc_inplace_add},
    {Py_nb_inplace_subtract, IRWinSinc_inplace_sub},
    {Py_nb_inplace_multiply, IRWinSinc_inplace_multiply},
    {Py_nb_inplace_true_divide, IRWinSinc_inplace_div},
    {Py_tp_new, IRWinSinc_new},
    {0, NULL}
};

/* FIR PyType_Spec declarations. */
static PyType_Spec IRWinSincType_spec =
{
    "_pyo.IRWinSinc_base",
    sizeof(IRWinSinc),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    IRWinSincType_slots
};

PyTypeObject *PyoCreateIRWinSincType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &IRWinSincType_spec, NULL);
}

/* Python source references and owned native ir_average processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    asig_ir_average dsp;
} IRAverage;

static void IRAverage_compute_next_data_frame(IRAverage *self)
{
    asig_ir_average_process(&self->dsp);
}

static int IRAverage_traverse(IRAverage *self, visitproc visit, void *arg)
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

static int IRAverage_clear(IRAverage *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_ir_average_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);


    return 0;
}

static void IRAverage_dealloc(IRAverage *self)
{
    pyo_GC_UNTRACK(self);
    IRAverage_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *IRAverage_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    int order = 32;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "order", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|iOO",
        keywords,
        &input,
        &order,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    IRAverage *self = (IRAverage *)type->tp_alloc(type, 0);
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
    asig_status status = asig_ir_average_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        order,
        NULL
    );
    if (convolve_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(IRAverage_compute_next_data_frame));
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

static PyObject *IRAverage_getServer(IRAverage *self)
{
    GET_SERVER
}

static PyObject *IRAverage_getStream(IRAverage *self)
{
    GET_STREAM
}

static PyObject *IRAverage_setMul(IRAverage *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *IRAverage_setAdd(IRAverage *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *IRAverage_setSub(IRAverage *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *IRAverage_setDiv(IRAverage *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *IRAverage_play(IRAverage *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *IRAverage_out(IRAverage *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *IRAverage_stop(IRAverage *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *IRAverage_multiply(IRAverage *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *IRAverage_inplace_multiply(IRAverage *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *IRAverage_add(IRAverage *self, PyObject *arg)
{
    ADD
}

static PyObject *IRAverage_inplace_add(IRAverage *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *IRAverage_sub(IRAverage *self, PyObject *arg)
{
    SUB
}

static PyObject *IRAverage_inplace_sub(IRAverage *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *IRAverage_div(IRAverage *self, PyObject *arg)
{
    DIV
}

static PyObject *IRAverage_inplace_div(IRAverage *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *IRAverage_getMulAttribute(IRAverage *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int IRAverage_setMulAttribute(IRAverage *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = IRAverage_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *IRAverage_getAddAttribute(IRAverage *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int IRAverage_setAddAttribute(IRAverage *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = IRAverage_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *IRAverage_getInputAttribute(IRAverage *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int IRAverage_setInputAttribute(IRAverage *self, PyObject *value, void *closure)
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

    if (asig_ir_average_set_input(&self->dsp, stream->core) != ASIG_OK)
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
static PyGetSetDef IRAverage_getset[] =
{

    {"input", (getter)IRAverage_getInputAttribute, (setter)IRAverage_setInputAttribute, NULL, NULL},
    {"mul", (getter)IRAverage_getMulAttribute, (setter)IRAverage_setMulAttribute, NULL, NULL},
    {"add", (getter)IRAverage_getAddAttribute, (setter)IRAverage_setAddAttribute, NULL, NULL},
    {NULL}
};

/* FIR PyMemberDef declarations. */
static PyMemberDef IRAverage_members[] =
{
    {"server", T_OBJECT_EX, offsetof(IRAverage, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(IRAverage, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* FIR PyMethodDef declarations. */
static PyMethodDef IRAverage_methods[] =
{
    {"getServer", (PyCFunction)IRAverage_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)IRAverage_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)IRAverage_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)IRAverage_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)IRAverage_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)IRAverage_setMul, METH_O, "Sets mul factor."},
    {"setAdd", (PyCFunction)IRAverage_setAdd, METH_O, "Sets add factor."},
    {"setSub", (PyCFunction)IRAverage_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)IRAverage_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* FIR PyType_Slot declarations. */
static PyType_Slot IRAverageType_slots[] =
{
    {Py_tp_dealloc, IRAverage_dealloc},
    {Py_tp_doc, "IRAverage objects. Moving average FIR filter."},
    {Py_tp_traverse, IRAverage_traverse},
    {Py_tp_clear, IRAverage_clear},
    {Py_tp_methods, IRAverage_methods},
    {Py_tp_members, IRAverage_members},
    {Py_tp_getset, IRAverage_getset},
    {Py_nb_add, IRAverage_add},
    {Py_nb_subtract, IRAverage_sub},
    {Py_nb_multiply, IRAverage_multiply},
    {Py_nb_true_divide, IRAverage_div},
    {Py_nb_inplace_add, IRAverage_inplace_add},
    {Py_nb_inplace_subtract, IRAverage_inplace_sub},
    {Py_nb_inplace_multiply, IRAverage_inplace_multiply},
    {Py_nb_inplace_true_divide, IRAverage_inplace_div},
    {Py_tp_new, IRAverage_new},
    {0, NULL}
};

/* FIR PyType_Spec declarations. */
static PyType_Spec IRAverageType_spec =
{
    "_pyo.IRAverage_base",
    sizeof(IRAverage),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    IRAverageType_slots
};

PyTypeObject *PyoCreateIRAverageType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &IRAverageType_spec, NULL);
}

/* Python source references and owned native ir_pulse processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter freq;
    AsigParameter bandwidth;
    asig_ir_pulse dsp;
} IRPulse;

static void IRPulse_compute_next_data_frame(IRPulse *self)
{
    asig_ir_pulse_process(&self->dsp);
}

static int IRPulse_traverse(IRPulse *self, visitproc visit, void *arg)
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
    Py_VISIT(self->bandwidth.object);
    Py_VISIT(self->bandwidth.stream);

    return 0;
}

static int IRPulse_clear(IRPulse *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_ir_pulse_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->bandwidth);

    return 0;
}

static void IRPulse_dealloc(IRPulse *self)
{
    pyo_GC_UNTRACK(self);
    IRPulse_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *IRPulse_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *freq = NULL;
    PyObject *bandwidth = NULL;
    int filter_type = 0;
    int order = 256;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq", "bw", "type", "order", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOiiOO",
        keywords,
        &input,
        &freq,
        &bandwidth,
        &filter_type,
        &order,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    IRPulse *self = (IRPulse *)type->tp_alloc(type, 0);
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
    asig_status status = asig_ir_pulse_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        order,
        filter_type,
        NULL
    );
    if (convolve_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(IRPulse_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (bandwidth)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setBandwidth", bandwidth);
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

static PyObject *IRPulse_getServer(IRPulse *self)
{
    GET_SERVER
}

static PyObject *IRPulse_getStream(IRPulse *self)
{
    GET_STREAM
}

static PyObject *IRPulse_setMul(IRPulse *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *IRPulse_setAdd(IRPulse *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *IRPulse_setSub(IRPulse *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *IRPulse_setDiv(IRPulse *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *IRPulse_play(IRPulse *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *IRPulse_out(IRPulse *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *IRPulse_stop(IRPulse *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *IRPulse_multiply(IRPulse *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *IRPulse_inplace_multiply(IRPulse *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *IRPulse_add(IRPulse *self, PyObject *arg)
{
    ADD
}

static PyObject *IRPulse_inplace_add(IRPulse *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *IRPulse_sub(IRPulse *self, PyObject *arg)
{
    SUB
}

static PyObject *IRPulse_inplace_sub(IRPulse *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *IRPulse_div(IRPulse *self, PyObject *arg)
{
    DIV
}

static PyObject *IRPulse_inplace_div(IRPulse *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *IRPulse_getMulAttribute(IRPulse *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int IRPulse_setMulAttribute(IRPulse *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = IRPulse_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *IRPulse_getAddAttribute(IRPulse *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int IRPulse_setAddAttribute(IRPulse *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = IRPulse_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *IRPulse_getInputAttribute(IRPulse *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int IRPulse_setInputAttribute(IRPulse *self, PyObject *value, void *closure)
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

    if (asig_ir_pulse_set_input(&self->dsp, stream->core) != ASIG_OK)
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

static void IRPulse_applyFreq(void *context, double value, const asig_stream *source)
{
    asig_ir_pulse *self = context;
    asig_status status;
    if (source)
    {
        status = asig_ir_pulse_set_freq_stream(self, source);
    }
    else
    {
        status = asig_ir_pulse_set_freq(self, value);
    }

    convolve_status(status);
}

static PyObject *IRPulse_setFreq(IRPulse *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, IRPulse_applyFreq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *IRPulse_getFreqAttribute(IRPulse *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int IRPulse_setFreqAttribute(IRPulse *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = IRPulse_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void IRPulse_applyBandwidth(void *context, double value, const asig_stream *source)
{
    asig_ir_pulse *self = context;
    asig_status status;
    if (source)
    {
        status = asig_ir_pulse_set_bandwidth_stream(self, source);
    }
    else
    {
        status = asig_ir_pulse_set_bandwidth(self, value);
    }

    convolve_status(status);
}

static PyObject *IRPulse_setBandwidth(IRPulse *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->bandwidth, IRPulse_applyBandwidth, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *IRPulse_getBandwidthAttribute(IRPulse *self, void *closure)
{
    return Asig_GetParameter(&self->bandwidth, self->dsp.bandwidth);
}

static int IRPulse_setBandwidthAttribute(IRPulse *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete bandwidth.");

        return -1;
    }

    PyObject *result = IRPulse_setBandwidth(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *IRPulse_setType(IRPulse *self, PyObject *arg)
{
    if (PyLong_Check(arg))
    {
        long value = PyLong_AsLong(arg);
        if (PyErr_Occurred())
        {
            return NULL;
        }

        if (value < INT_MIN || value > INT_MAX)
        {
            PyErr_SetString(PyExc_OverflowError, "Filter type does not fit a C integer.");

            return NULL;
        }

        if (convolve_status(asig_ir_pulse_set_type(&self->dsp, (int)value)) < 0)
        {
            return NULL;
        }
    }

    Py_RETURN_NONE;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef IRPulse_getset[] =
{
    {"freq", (getter)IRPulse_getFreqAttribute, (setter)IRPulse_setFreqAttribute, NULL, NULL},
    {"bandwidth", (getter)IRPulse_getBandwidthAttribute, (setter)IRPulse_setBandwidthAttribute, NULL, NULL},

    {"input", (getter)IRPulse_getInputAttribute, (setter)IRPulse_setInputAttribute, NULL, NULL},
    {"mul", (getter)IRPulse_getMulAttribute, (setter)IRPulse_setMulAttribute, NULL, NULL},
    {"add", (getter)IRPulse_getAddAttribute, (setter)IRPulse_setAddAttribute, NULL, NULL},
    {NULL}
};

/* FIR PyMemberDef declarations. */
static PyMemberDef IRPulse_members[] =
{
    {"server", T_OBJECT_EX, offsetof(IRPulse, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(IRPulse, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* FIR PyMethodDef declarations. */
static PyMethodDef IRPulse_methods[] =
{
    {"getServer", (PyCFunction)IRPulse_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)IRPulse_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)IRPulse_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)IRPulse_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)IRPulse_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setFreq", (PyCFunction)IRPulse_setFreq, METH_O, "Sets center/cutoff frequency."},
    {"setBandwidth", (PyCFunction)IRPulse_setBandwidth, METH_O, "Sets bandwidth in Hz."},
    {"setType", (PyCFunction)IRPulse_setType, METH_O, "Sets filter type factor."},
    {"setMul", (PyCFunction)IRPulse_setMul, METH_O, "Sets mul factor."},
    {"setAdd", (PyCFunction)IRPulse_setAdd, METH_O, "Sets add factor."},
    {"setSub", (PyCFunction)IRPulse_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)IRPulse_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* FIR PyType_Slot declarations. */
static PyType_Slot IRPulseType_slots[] =
{
    {Py_tp_dealloc, IRPulse_dealloc},
    {Py_tp_doc, "IRPulse objects. Windowed-sinc filter."},
    {Py_tp_traverse, IRPulse_traverse},
    {Py_tp_clear, IRPulse_clear},
    {Py_tp_methods, IRPulse_methods},
    {Py_tp_members, IRPulse_members},
    {Py_tp_getset, IRPulse_getset},
    {Py_nb_add, IRPulse_add},
    {Py_nb_subtract, IRPulse_sub},
    {Py_nb_multiply, IRPulse_multiply},
    {Py_nb_true_divide, IRPulse_div},
    {Py_nb_inplace_add, IRPulse_inplace_add},
    {Py_nb_inplace_subtract, IRPulse_inplace_sub},
    {Py_nb_inplace_multiply, IRPulse_inplace_multiply},
    {Py_nb_inplace_true_divide, IRPulse_inplace_div},
    {Py_tp_new, IRPulse_new},
    {0, NULL}
};

/* FIR PyType_Spec declarations. */
static PyType_Spec IRPulseType_spec =
{
    "_pyo.IRPulse_base",
    sizeof(IRPulse),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    IRPulseType_slots
};

PyTypeObject *PyoCreateIRPulseType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &IRPulseType_spec, NULL);
}

/* Python source references and owned native ir_fm processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter carrier;
    AsigParameter ratio;
    AsigParameter index;
    asig_ir_fm dsp;
} IRFM;

static void IRFM_compute_next_data_frame(IRFM *self)
{
    asig_ir_fm_process(&self->dsp);
}

static int IRFM_traverse(IRFM *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->carrier.object);
    Py_VISIT(self->carrier.stream);
    Py_VISIT(self->ratio.object);
    Py_VISIT(self->ratio.stream);
    Py_VISIT(self->index.object);
    Py_VISIT(self->index.stream);

    return 0;
}

static int IRFM_clear(IRFM *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_ir_fm_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->carrier);
    Asig_ClearParameter(&self->ratio);
    Asig_ClearParameter(&self->index);

    return 0;
}

static void IRFM_dealloc(IRFM *self)
{
    pyo_GC_UNTRACK(self);
    IRFM_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *IRFM_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *carrier = NULL;
    PyObject *ratio = NULL;
    PyObject *index = NULL;
    int order = 256;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "carrier", "ratio", "index", "order", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOiOO",
        keywords,
        &input,
        &carrier,
        &ratio,
        &index,
        &order,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    IRFM *self = (IRFM *)type->tp_alloc(type, 0);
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
    asig_status status = asig_ir_fm_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        order,
        NULL
    );
    if (convolve_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(IRFM_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (carrier)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setCarrier", carrier);
    }

    if (ratio)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setRatio", ratio);
    }

    if (index)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setIndex", index);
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

static PyObject *IRFM_getServer(IRFM *self)
{
    GET_SERVER
}

static PyObject *IRFM_getStream(IRFM *self)
{
    GET_STREAM
}

static PyObject *IRFM_setMul(IRFM *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *IRFM_setAdd(IRFM *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *IRFM_setSub(IRFM *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *IRFM_setDiv(IRFM *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *IRFM_play(IRFM *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *IRFM_out(IRFM *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *IRFM_stop(IRFM *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *IRFM_multiply(IRFM *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *IRFM_inplace_multiply(IRFM *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *IRFM_add(IRFM *self, PyObject *arg)
{
    ADD
}

static PyObject *IRFM_inplace_add(IRFM *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *IRFM_sub(IRFM *self, PyObject *arg)
{
    SUB
}

static PyObject *IRFM_inplace_sub(IRFM *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *IRFM_div(IRFM *self, PyObject *arg)
{
    DIV
}

static PyObject *IRFM_inplace_div(IRFM *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *IRFM_getMulAttribute(IRFM *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int IRFM_setMulAttribute(IRFM *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = IRFM_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *IRFM_getAddAttribute(IRFM *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int IRFM_setAddAttribute(IRFM *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = IRFM_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *IRFM_getInputAttribute(IRFM *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int IRFM_setInputAttribute(IRFM *self, PyObject *value, void *closure)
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

    if (asig_ir_fm_set_input(&self->dsp, stream->core) != ASIG_OK)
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

static void IRFM_applyCarrier(void *context, double value, const asig_stream *source)
{
    asig_ir_fm *self = context;
    asig_status status;
    if (source)
    {
        status = asig_ir_fm_set_carrier_stream(self, source);
    }
    else
    {
        status = asig_ir_fm_set_carrier(self, value);
    }

    convolve_status(status);
}

static PyObject *IRFM_setCarrier(IRFM *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->carrier, IRFM_applyCarrier, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *IRFM_getCarrierAttribute(IRFM *self, void *closure)
{
    return Asig_GetParameter(&self->carrier, self->dsp.carrier);
}

static int IRFM_setCarrierAttribute(IRFM *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete carrier.");

        return -1;
    }

    PyObject *result = IRFM_setCarrier(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void IRFM_applyRatio(void *context, double value, const asig_stream *source)
{
    asig_ir_fm *self = context;
    asig_status status;
    if (source)
    {
        status = asig_ir_fm_set_ratio_stream(self, source);
    }
    else
    {
        status = asig_ir_fm_set_ratio(self, value);
    }

    convolve_status(status);
}

static PyObject *IRFM_setRatio(IRFM *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->ratio, IRFM_applyRatio, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *IRFM_getRatioAttribute(IRFM *self, void *closure)
{
    return Asig_GetParameter(&self->ratio, self->dsp.ratio);
}

static int IRFM_setRatioAttribute(IRFM *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete ratio.");

        return -1;
    }

    PyObject *result = IRFM_setRatio(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void IRFM_applyIndex(void *context, double value, const asig_stream *source)
{
    asig_ir_fm *self = context;
    asig_status status;
    if (source)
    {
        status = asig_ir_fm_set_index_stream(self, source);
    }
    else
    {
        status = asig_ir_fm_set_index(self, value);
    }

    convolve_status(status);
}

static PyObject *IRFM_setIndex(IRFM *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->index, IRFM_applyIndex, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *IRFM_getIndexAttribute(IRFM *self, void *closure)
{
    return Asig_GetParameter(&self->index, self->dsp.index);
}

static int IRFM_setIndexAttribute(IRFM *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete index.");

        return -1;
    }

    PyObject *result = IRFM_setIndex(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef IRFM_getset[] =
{
    {"carrier", (getter)IRFM_getCarrierAttribute, (setter)IRFM_setCarrierAttribute, NULL, NULL},
    {"ratio", (getter)IRFM_getRatioAttribute, (setter)IRFM_setRatioAttribute, NULL, NULL},
    {"index", (getter)IRFM_getIndexAttribute, (setter)IRFM_setIndexAttribute, NULL, NULL},

    {"input", (getter)IRFM_getInputAttribute, (setter)IRFM_setInputAttribute, NULL, NULL},
    {"mul", (getter)IRFM_getMulAttribute, (setter)IRFM_setMulAttribute, NULL, NULL},
    {"add", (getter)IRFM_getAddAttribute, (setter)IRFM_setAddAttribute, NULL, NULL},
    {NULL}
};

/* FIR PyMemberDef declarations. */
static PyMemberDef IRFM_members[] =
{
    {"server", T_OBJECT_EX, offsetof(IRFM, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(IRFM, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* FIR PyMethodDef declarations. */
static PyMethodDef IRFM_methods[] =
{
    {"getServer", (PyCFunction)IRFM_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)IRFM_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)IRFM_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)IRFM_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)IRFM_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setCarrier", (PyCFunction)IRFM_setCarrier, METH_O, "Sets carrier frequency."},
    {"setRatio", (PyCFunction)IRFM_setRatio, METH_O, "Sets ratio."},
    {"setIndex", (PyCFunction)IRFM_setIndex, METH_O, "Sets the modulation index."},
    {"setMul", (PyCFunction)IRFM_setMul, METH_O, "Sets mul factor."},
    {"setAdd", (PyCFunction)IRFM_setAdd, METH_O, "Sets add factor."},
    {"setSub", (PyCFunction)IRFM_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)IRFM_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* FIR PyType_Slot declarations. */
static PyType_Slot IRFMType_slots[] =
{
    {Py_tp_dealloc, IRFM_dealloc},
    {Py_tp_doc, "IRFM objects. Convolve an input signal with a frequency modulation spectrum."},
    {Py_tp_traverse, IRFM_traverse},
    {Py_tp_clear, IRFM_clear},
    {Py_tp_methods, IRFM_methods},
    {Py_tp_members, IRFM_members},
    {Py_tp_getset, IRFM_getset},
    {Py_nb_add, IRFM_add},
    {Py_nb_subtract, IRFM_sub},
    {Py_nb_multiply, IRFM_multiply},
    {Py_nb_true_divide, IRFM_div},
    {Py_nb_inplace_add, IRFM_inplace_add},
    {Py_nb_inplace_subtract, IRFM_inplace_sub},
    {Py_nb_inplace_multiply, IRFM_inplace_multiply},
    {Py_nb_inplace_true_divide, IRFM_inplace_div},
    {Py_tp_new, IRFM_new},
    {0, NULL}
};

/* FIR PyType_Spec declarations. */
static PyType_Spec IRFMType_spec =
{
    "_pyo.IRFM_base",
    sizeof(IRFM),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    IRFMType_slots
};

PyTypeObject *PyoCreateIRFMType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &IRFMType_spec, NULL);
}
