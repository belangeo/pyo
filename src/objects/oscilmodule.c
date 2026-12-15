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
#include <math.h>
#include "pyomodule.h"
#include "streammodule.h"
#include "servermodule.h"
#include "dummymodule.h"
#include "tablemodule.h"
#include "interpolation.h"
#include "asigmodule.h"

#include <limits.h>

/* Sine object */
typedef struct
{
    asig_audio_HEAD
    AsigParameter freq;
    AsigParameter phase;
    asig_sine dsp;
} Sine;

static void Sine_applyFreq(void *context, double value, const asig_stream *source)
{
    asig_sine *object = context;
    if (source)
        asig_sine_set_freq_stream(object, source);
    else
        asig_sine_set_freq(object, value);
}

static void Sine_applyPhase(void *context, double value, const asig_stream *source)
{
    asig_sine *object = context;
    if (source)
        asig_sine_set_phase_stream(object, source);
    else
        asig_sine_set_phase(object, value);
}

static void Sine_compute_next_data_frame(Sine *self)
{
    asig_sine_process(&self->dsp);
}

static int Sine_traverse(Sine *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->phase.object);
    Py_VISIT(self->phase.stream);
    return 0;
}

static int Sine_clear(Sine *self)
{
    /* GC can clear a parameter cycle before tp_dealloc. Disconnect both
     * registries while the server reference is still available. */
    if (self->server && self->stream)
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    if (self->stream)
        Stream_unbindCore(self->stream);
    asig_sine_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->phase);
    return 0;
}

static void Sine_dealloc(Sine *self)
{
    pyo_GC_UNTRACK(self);
    Sine_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject*)self);
}

static PyObject *Sine_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    asig_status status;
    PyObject *freqtmp = NULL, *phasetmp = NULL, *multmp = NULL, *addtmp = NULL;

    Sine *self;
    self = (Sine *)type->tp_alloc(type, 0);
    if (self == NULL)
        return NULL;

    INIT_OBJECT_COMMON_DSP
    status = asig_sine_init_from_server(&self->dsp, &((Server *)self->server)->dsp, NULL);
    if (status != ASIG_OK)
    {
        if (status == ASIG_OUT_OF_MEMORY)
            PyErr_NoMemory();
        else
            PyErr_SetString(PyExc_ValueError, "Invalid Sine processing configuration.");
        Py_DECREF(self);
        return NULL;
    }

    Stream_bindCore(self->stream, asig_sine_get_stream(&self->dsp));
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Sine_compute_next_data_frame));

    static char *kwlist[] = {"freq", "phase", "mul", "add", NULL};

    if (! PyArg_ParseTupleAndKeywords(args, kwds, "|OOOO", kwlist, &freqtmp, &phasetmp, &multmp, &addtmp))
    {
        Py_DECREF(self);
        return NULL;
    }

    if (freqtmp)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freqtmp);
    }

    if (phasetmp)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setPhase", phasetmp);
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

static PyObject *Sine_getServer(Sine *self)
{
    GET_SERVER
};

static PyObject *Sine_getStream(Sine *self)
{
    GET_STREAM
};

static PyObject *Sine_setMul(Sine *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
};

static PyObject *Sine_setAdd(Sine *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
};

static PyObject *Sine_setSub(Sine *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
};

static PyObject *Sine_setDiv(Sine *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
};

static PyObject *Sine_play(Sine *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Sine_out(Sine *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Sine_stop(Sine *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Sine_multiply(Sine *self, PyObject *arg)
{
    MULTIPLY
};

static PyObject *Sine_inplace_multiply(Sine *self, PyObject *arg)
{
    INPLACE_MULTIPLY
};

static PyObject *Sine_add(Sine *self, PyObject *arg)
{
    ADD
};

static PyObject *Sine_inplace_add(Sine *self, PyObject *arg)
{
    INPLACE_ADD
};

static PyObject *Sine_sub(Sine *self, PyObject *arg)
{
    SUB
};

static PyObject *Sine_inplace_sub(Sine *self, PyObject *arg)
{
    INPLACE_SUB
};

static PyObject *Sine_div(Sine *self, PyObject *arg)
{
    DIV
};

static PyObject *Sine_inplace_div(Sine *self, PyObject *arg)
{
    INPLACE_DIV
};

static PyObject *Sine_setFreq(Sine *self, PyObject *arg)
{
    return Asig_SetParameter(
        arg,
        &self->freq,
        Sine_applyFreq,
        &self->dsp,
        self->dsp.base.bufsize
    );
}

static PyObject *Sine_setPhase(Sine *self, PyObject *arg)
{
    return Asig_SetParameter(
        arg,
        &self->phase,
        Sine_applyPhase,
        &self->dsp,
        self->dsp.base.bufsize
    );
}

static PyObject *Sine_reset(Sine *self)
{
    asig_sine_reset(&self->dsp);
    Py_RETURN_NONE;
}

static PyObject *Sine_getMulAttribute(Sine *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Sine_setMulAttribute(Sine *self, PyObject *value, void *closure)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");
        return -1;
    }

    PyObject *result = Sine_setMul(self, value);
    if (result == NULL)
        return -1;
    Py_DECREF(result);
    return 0;
}

static PyObject *Sine_getAddAttribute(Sine *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Sine_setAddAttribute(Sine *self, PyObject *value, void *closure)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");
        return -1;
    }

    PyObject *result = Sine_setAdd(self, value);
    if (result == NULL)
        return -1;
    Py_DECREF(result);
    return 0;
}

static PyObject *Sine_getFreqAttribute(Sine *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int Sine_setFreqAttribute(Sine *self, PyObject *value, void *closure)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");
        return -1;
    }

    PyObject *result = Sine_setFreq(self, value);
    if (result == NULL)
        return -1;
    Py_DECREF(result);
    return 0;
}

static PyObject *Sine_getPhaseAttribute(Sine *self, void *closure)
{
    return Asig_GetParameter(&self->phase, self->dsp.phase);
}

static int Sine_setPhaseAttribute(Sine *self, PyObject *value, void *closure)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete phase.");
        return -1;
    }

    PyObject *result = Sine_setPhase(self, value);
    if (result == NULL)
        return -1;
    Py_DECREF(result);
    return 0;
}

/* Python properties backed by native parameter state. */
static PyGetSetDef Sine_getset[] = {
    {"mul", (getter)Sine_getMulAttribute, (setter)Sine_setMulAttribute, NULL, NULL},
    {"add", (getter)Sine_getAddAttribute, (setter)Sine_setAddAttribute, NULL, NULL},
    {"freq", (getter)Sine_getFreqAttribute, (setter)Sine_setFreqAttribute, NULL, NULL},
    {"phase", (getter)Sine_getPhaseAttribute, (setter)Sine_setPhaseAttribute, NULL, NULL},
    {NULL}
};

/* Python-visible object lifetime references. */
static PyMemberDef Sine_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Sine, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Sine, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Methods exposed by the Python audio object. */
static PyMethodDef Sine_methods[] =
{
    {"getServer", (PyCFunction)Sine_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Sine_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Sine_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Sine_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Sine_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setFreq", (PyCFunction)Sine_setFreq, METH_O, "Sets oscillator frequency in cycle per second."},
    {"setPhase", (PyCFunction)Sine_setPhase, METH_O, "Sets oscillator phase between 0 and 1."},
    {"reset", (PyCFunction)Sine_reset, METH_NOARGS, "Resets pointer position to 0."},
    {"setMul", (PyCFunction)Sine_setMul, METH_O, "Sets Sine mul factor."},
    {"setAdd", (PyCFunction)Sine_setAdd, METH_O, "Sets Sine add factor."},
    {"setSub", (PyCFunction)Sine_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Sine_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python type lifecycle, attribute and arithmetic slots. */
static PyType_Slot SineType_slots[] = {
    {Py_tp_dealloc, Sine_dealloc},
    {Py_tp_doc, "Sine objects. Generates a sinewave."},
    {Py_tp_traverse, Sine_traverse},
    {Py_tp_clear, Sine_clear},
    {Py_tp_methods, Sine_methods},
    {Py_tp_members, Sine_members},
    {Py_tp_getset, Sine_getset},
    {Py_tp_new, Sine_new},
    {Py_nb_add, Sine_add},
    {Py_nb_subtract, Sine_sub},
    {Py_nb_multiply, Sine_multiply},
    {Py_nb_true_divide, Sine_div},
    {Py_nb_inplace_add, Sine_inplace_add},
    {Py_nb_inplace_subtract, Sine_inplace_sub},
    {Py_nb_inplace_multiply, Sine_inplace_multiply},
    {Py_nb_inplace_true_divide, Sine_inplace_div},
    {0, NULL}
};

/* Python type name, instance size and supported lifecycle slots. */
static PyType_Spec SineType_spec =
{
    "_pyo.Sine_base",
    sizeof(Sine),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    SineType_slots
};

PyTypeObject *PyoCreateSineType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SineType_spec, NULL);
}

/* Python references around the native waveform reader and trigger storage. */
typedef struct
{
    asig_audio_HEAD
    TableStream *table;
    AsigParameter freq;
    TriggerStream *trig_stream;
    asig_table_read dsp;
} TableRead;

static void TableRead_applyFreq(void *object, double value, const asig_stream *source)
{
    asig_table_read *self = object;
    if (source)
    {
        asig_table_read_set_freq_stream(self, source);
    }
    else
    {
        asig_table_read_set_freq(self, value);
    }
}

static void TableRead_compute_next_data_frame(TableRead *self)
{
    asig_table_read_process(&self->dsp);
}

static int TableRead_traverse(TableRead *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->table);
    Py_VISIT(self->trig_stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    return 0;
}

static int TableRead_clear(TableRead *self)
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

    asig_table_read_destroy(&self->dsp);
    Py_CLEAR(self->trig_stream);
    Py_CLEAR(self->table);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);
    return 0;
}

static void TableRead_dealloc(TableRead *self)
{
    pyo_GC_UNTRACK(self);
    TableRead_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *TableRead_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *table, *freq = NULL, *mul = NULL, *add = NULL;
    int loop = 0, interp = 2;
    static char *keywords[] = {"table", "freq", "loop", "interp", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OiiOO", keywords, &table, &freq, &loop, &interp, &mul, &add))
    {
        return NULL;
    }

    TableRead *self = (TableRead *)type->tp_alloc(type, 0);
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

    asig_status status = asig_table_read_init_from_server(
        &self->dsp, &((Server *)self->server)->dsp, self->table->core, NULL);
    if (status != ASIG_OK)
    {
        if (status == ASIG_OUT_OF_MEMORY)
        {
            PyErr_NoMemory();
        }
        else
        {
            PyErr_SetString(PyExc_ValueError, "Invalid reader configuration.");
        }

        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TableRead_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    asig_table_read_set_loop(&self->dsp, loop);
    if (asig_table_read_set_interp(&self->dsp, interp) != ASIG_OK)
    {
        PyErr_SetString(PyExc_ValueError, "Interpolation must be between zero and four.");
        Py_DECREF(self);
        return NULL;
    }

    self->trig_stream = (TriggerStream *)PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM)->tp_alloc(
        PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM), 0);
    if (!self->trig_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->trig_stream->data = self->dsp.triggers;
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

static PyObject *TableRead_getServer(TableRead *self)
{
    GET_SERVER
}

static PyObject *TableRead_getStream(TableRead *self)
{
    GET_STREAM
}

static PyObject *TableRead_getTriggerStream(TableRead *self)
{
    if (!self->trig_stream)
    {
        PyErr_SetString(PyExc_RuntimeError, "Trigger stream is unavailable.");
        return NULL;
    }

    if (!self->trig_stream->owner)
    {
        Py_INCREF(self);
        self->trig_stream->owner = (PyObject *)self;
    }

    Py_INCREF(self->trig_stream);
    return (PyObject *)self->trig_stream;
}

static PyObject *TableRead_setMul(TableRead *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *TableRead_setAdd(TableRead *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *TableRead_setSub(TableRead *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *TableRead_setDiv(TableRead *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *TableRead_play(TableRead *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
    if (result)
    {
        self->dsp.pointer_pos = 0;
        self->dsp.init = 1;
        self->dsp.go = 1;
    }

    return result;
}

static PyObject *TableRead_out(TableRead *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
    if (result)
    {
        self->dsp.pointer_pos = 0;
        self->dsp.init = 1;
        self->dsp.go = 1;
    }

    return result;
}

static PyObject *TableRead_stop(TableRead *self, PyObject *args, PyObject *kwds)
{
    float wait = 0;
    static char *keywords[] = {"wait", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "|f", keywords, &wait))
    {
        return NULL;
    }

    if (wait == 0)
    {
        asig_table_read_stop(&self->dsp);
    }
    else
    {
        self->dsp.base.stream.buffer_count = 0;
        self->dsp.base.stream.duration = (int)roundf((wait * self->dsp.base.sr) / self->dsp.base.bufsize + 0.5);
    }

    Py_RETURN_NONE;
}

static PyObject *TableRead_multiply(TableRead *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *TableRead_inplace_multiply(TableRead *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *TableRead_add(TableRead *self, PyObject *arg)
{
    ADD
}

static PyObject *TableRead_inplace_add(TableRead *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *TableRead_sub(TableRead *self, PyObject *arg)
{
    SUB
}

static PyObject *TableRead_inplace_sub(TableRead *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *TableRead_div(TableRead *self, PyObject *arg)
{
    DIV
}

static PyObject *TableRead_inplace_div(TableRead *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *TableRead_getTable(TableRead *self)
{
    Py_INCREF(self->table);
    return (PyObject *)self->table;
}

static PyObject *TableRead_setTable(TableRead *self, PyObject *arg)
{
    TableStream *next = Asig_GetTable(arg);
    if (!next)
    {
        return NULL;
    }

    asig_table_read_set_table(&self->dsp, next->core);
    Py_XSETREF(self->table, next);
    Py_RETURN_NONE;
}

static PyObject *TableRead_setFreq(TableRead *self, PyObject *arg)
{
    return Asig_SetParameter(
        arg,
        &self->freq,
        TableRead_applyFreq,
        &self->dsp,
        self->dsp.base.bufsize
    );
}

static PyObject *TableRead_setLoop(TableRead *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (value == -1 && PyErr_Occurred())
    {
        return NULL;
    }

    asig_table_read_set_loop(&self->dsp, value);
    Py_RETURN_NONE;
}

static PyObject *TableRead_setKeepLast(TableRead *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (value == -1 && PyErr_Occurred())
    {
        return NULL;
    }

    asig_table_read_set_keep_last(&self->dsp, value);
    Py_RETURN_NONE;
}

static PyObject *TableRead_setInterp(TableRead *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (value == -1 && PyErr_Occurred())
    {
        return NULL;
    }

    if (asig_table_read_set_interp(&self->dsp, value) != ASIG_OK)
    {
        PyErr_SetString(PyExc_ValueError, "Interpolation must be between zero and four.");
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *TableRead_reset(TableRead *self)
{
    asig_table_read_reset(&self->dsp);
    Py_RETURN_NONE;
}

static PyObject *TableRead_get_freq(TableRead *self, void *closure)
{
    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int TableRead_set_freq(TableRead *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");
        return -1;
    }

    PyObject *result = TableRead_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *TableRead_get_mul(TableRead *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int TableRead_set_mul(TableRead *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");
        return -1;
    }

    PyObject *result = TableRead_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *TableRead_get_add(TableRead *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int TableRead_set_add(TableRead *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");
        return -1;
    }

    PyObject *result = TableRead_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *TableRead_get_loop(TableRead *self, void *closure)
{
    return PyLong_FromLong(self->dsp.loop);
}

static int TableRead_set_loop(TableRead *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete loop.");
        return -1;
    }

    PyObject *result = TableRead_setLoop(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *TableRead_get_interp(TableRead *self, void *closure)
{
    return PyLong_FromLong(self->dsp.interp);
}

static int TableRead_set_interp(TableRead *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete interp.");
        return -1;
    }

    PyObject *result = TableRead_setInterp(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

/* Python properties backed by native state. */
static PyGetSetDef TableRead_getset[] = {
    {"freq", (getter)TableRead_get_freq, (setter)TableRead_set_freq, NULL, NULL},
    {"mul", (getter)TableRead_get_mul, (setter)TableRead_set_mul, NULL, NULL},
    {"add", (getter)TableRead_get_add, (setter)TableRead_set_add, NULL, NULL},
    {"loop", (getter)TableRead_get_loop, (setter)TableRead_set_loop, NULL, NULL},
    {"interp", (getter)TableRead_get_interp, (setter)TableRead_set_interp, NULL, NULL},
    {NULL}
};

/* Python-visible lifetime references. */
static PyMemberDef TableRead_members[] = {
    {"server", T_OBJECT_EX, offsetof(TableRead, server), 0, "Server."},
    {"stream", T_OBJECT_EX, offsetof(TableRead, stream), 0, "Audio stream."},
    {"table", T_OBJECT_EX, offsetof(TableRead, table), READONLY, "Table stream."},
    {NULL}
};

static PyMethodDef TableRead_methods[] =
{
    {"getTable", (PyCFunction)TableRead_getTable, METH_NOARGS, "Returns waveform table object."},
    {"getServer", (PyCFunction)TableRead_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TableRead_getStream, METH_NOARGS, "Returns stream object."},
    {"_getTriggerStream", (PyCFunction)TableRead_getTriggerStream, METH_NOARGS, "Returns trigger stream object."},
    {"play", (PyCFunction)TableRead_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)TableRead_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)TableRead_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setTable", (PyCFunction)TableRead_setTable, METH_O, "Sets oscillator table."},
    {"setFreq", (PyCFunction)TableRead_setFreq, METH_O, "Sets oscillator frequency in cycle per second."},
    {"setLoop", (PyCFunction)TableRead_setLoop, METH_O, "Sets the looping mode."},
    {"setInterp", (PyCFunction)TableRead_setInterp, METH_O, "Sets reader interpolation mode."},
    {"setKeepLast", (PyCFunction)TableRead_setKeepLast, METH_O, "Sets keepLast mode."},
    {"reset", (PyCFunction)TableRead_reset, METH_NOARGS, "Resets pointer position to 0."},
    {"setMul", (PyCFunction)TableRead_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)TableRead_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)TableRead_setSub, METH_O, "Sets oscillator inverse add factor."},
    {"setDiv", (PyCFunction)TableRead_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

static PyType_Slot TableReadType_slots[] = {
    {Py_tp_dealloc, TableRead_dealloc},
    {Py_tp_doc, "TableRead objects. Generates an oscillatory waveform."},
    {Py_tp_traverse, TableRead_traverse},
    {Py_tp_clear, TableRead_clear},
    {Py_tp_methods, TableRead_methods},
    {Py_tp_members, TableRead_members},
    {Py_tp_getset, TableRead_getset},
    {Py_tp_new, TableRead_new},
    {Py_nb_add, TableRead_add},
    {Py_nb_subtract, TableRead_sub},
    {Py_nb_multiply, TableRead_multiply},
    {Py_nb_true_divide, TableRead_div},
    {Py_nb_inplace_add, TableRead_inplace_add},
    {Py_nb_inplace_subtract, TableRead_inplace_sub},
    {Py_nb_inplace_multiply, TableRead_inplace_multiply},
    {Py_nb_inplace_true_divide, TableRead_inplace_div},
    {0, NULL}
};

static PyType_Spec TableReadType_spec =
{
    "_pyo.TableRead_base",
    sizeof(TableRead),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TableReadType_slots
};

PyTypeObject *
PyoCreateTableReadType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TableReadType_spec, NULL);
}

/* Translate native validation and allocation errors at the Python boundary. */
static int oscillator_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid oscillator configuration, table, control or view connection.");
    }

    return -1;
}

/* Preserve integer bounds before crossing the checked native API. */
static int oscillator_integer(PyObject *arg, int *value, int numeric)
{
    PyObject *number = numeric ? PyNumber_Long(arg) : Py_NewRef(arg);
    if (!number)
    {
        return -1;
    }

    long parsed = PyLong_AsLong(number);
    Py_DECREF(number);
    if (parsed == -1 && PyErr_Occurred())
    {
        return -1;
    }

    if (parsed < INT_MIN || parsed > INT_MAX)
    {
        PyErr_SetString(PyExc_OverflowError, "Oscillator setting does not fit an int.");

        return -1;
    }

    *value = (int)parsed;

    return 0;
}

/* Python owners and concrete native FastSine state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter freq;
    asig_fast_sine dsp;
} FastSine;

static void FastSine_compute(FastSine *self)
{
    asig_fast_sine_process(&self->dsp);
}

static int FastSine_traverse(FastSine *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);

    return 0;
}

static int FastSine_clear(FastSine *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_fast_sine_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->freq);
    Py_CLEAR(self->server);

    return 0;
}

static void FastSine_dealloc(FastSine *self)
{
    pyo_GC_UNTRACK(self);
    FastSine_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *FastSine_getServer(FastSine *self)
{
    GET_SERVER
}

static PyObject *FastSine_getStream(FastSine *self)
{
    GET_STREAM
}

static PyObject *FastSine_play(FastSine *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *FastSine_stop(FastSine *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *FastSine_setMul(FastSine *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *FastSine_setAdd(FastSine *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *FastSine_setDiv(FastSine *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *FastSine_setSub(FastSine *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *FastSine_multiply(FastSine *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *FastSine_add(FastSine *self, PyObject *arg)
{
    ADD
}

static PyObject *FastSine_sub(FastSine *self, PyObject *arg)
{
    SUB
}

static PyObject *FastSine_div(FastSine *self, PyObject *arg)
{
    DIV
}

static PyObject *FastSine_inplace_multiply(FastSine *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *FastSine_inplace_add(FastSine *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *FastSine_inplace_sub(FastSine *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *FastSine_inplace_div(FastSine *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *FastSine_get_mul(FastSine *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int FastSine_set_mul(FastSine *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = FastSine_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *FastSine_get_add(FastSine *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int FastSine_set_add(FastSine *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = FastSine_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *FastSine_out(FastSine *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void FastSine_apply_freq(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_fast_sine_set_freq(object, value, source));
}

static PyObject *FastSine_setFreq(FastSine *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, FastSine_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *FastSine_setQuality(FastSine *self, PyObject *arg)
{
    int value;
    if (oscillator_integer(arg, &value, 0) < 0 ||
        oscillator_error(asig_fast_sine_set_quality(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *FastSine_get_freq(FastSine *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int FastSine_set_freq(FastSine *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = FastSine_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *FastSine_get_initphase(FastSine *self, void *closure)
{
    (void)closure;

    return PyFloat_FromDouble(self->dsp.initphase);
}

static PyObject *FastSine_get_quality(FastSine *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.quality);
}

static int FastSine_set_quality(FastSine *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete quality.");

        return -1;
    }

    PyObject *result = FastSine_setQuality(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *FastSine_reset(FastSine *self)
{
    asig_fast_sine_reset(&self->dsp);

    Py_RETURN_NONE;
}

static PyObject *FastSine_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *freq = NULL;
    double initphase = 0;
    int quality = 1;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"freq", "initphase", "quality", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "|OdiOO",
        keywords,
        &freq,
        &initphase,
        &quality,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    FastSine *self = (FastSine *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (oscillator_error(asig_fast_sine_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        (asig_sample)initphase,
        quality,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(FastSine_compute));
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef FastSine_getset[] = {
    {"freq", (getter)FastSine_get_freq, (setter)FastSine_set_freq, NULL, NULL},
    {"initphase", (getter)FastSine_get_initphase, NULL, NULL, NULL},
    {"quality", (getter)FastSine_get_quality, (setter)FastSine_set_quality, NULL, NULL},
    {"mul", (getter)FastSine_get_mul, (setter)FastSine_set_mul, NULL, NULL},
    {"add", (getter)FastSine_get_add, (setter)FastSine_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef FastSine_members[] = {
    {"server", T_OBJECT_EX, offsetof(FastSine, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(FastSine, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef FastSine_methods[] = {
    {"getServer", (PyCFunction)FastSine_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)FastSine_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)FastSine_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)FastSine_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)FastSine_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setFreq", (PyCFunction)FastSine_setFreq, METH_O, "setFreq."},
    {"setQuality", (PyCFunction)FastSine_setQuality, METH_O, "setQuality."},
    {"reset", (PyCFunction)FastSine_reset, METH_NOARGS, "reset."},
    {"setMul", (PyCFunction)FastSine_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)FastSine_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)FastSine_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)FastSine_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot FastSineType_slots[] = {
    {Py_tp_dealloc, FastSine_dealloc},
    {Py_tp_traverse, FastSine_traverse},
    {Py_tp_clear, FastSine_clear},
    {Py_tp_methods, FastSine_methods},
    {Py_tp_members, FastSine_members},
    {Py_tp_getset, FastSine_getset},
    {Py_tp_new, FastSine_new},
    {Py_nb_add, FastSine_add},
    {Py_nb_subtract, FastSine_sub},
    {Py_nb_multiply, FastSine_multiply},
    {Py_nb_true_divide, FastSine_div},
    {Py_nb_inplace_add, FastSine_inplace_add},
    {Py_nb_inplace_subtract, FastSine_inplace_sub},
    {Py_nb_inplace_multiply, FastSine_inplace_multiply},
    {Py_nb_inplace_true_divide, FastSine_inplace_div},
    {Py_tp_doc, "FastSine native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec FastSineType_spec = {
    "_pyo.FastSine_base", sizeof(FastSine), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, FastSineType_slots
};

PyTypeObject *PyoCreateFastSineType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &FastSineType_spec, NULL);
}

/* Python owners and concrete native SineLoop state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter freq;
    AsigParameter feedback;
    asig_sine_loop dsp;
} SineLoop;

static void SineLoop_compute(SineLoop *self)
{
    asig_sine_loop_process(&self->dsp);
}

static int SineLoop_traverse(SineLoop *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->feedback.object);
    Py_VISIT(self->feedback.stream);

    return 0;
}

static int SineLoop_clear(SineLoop *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_sine_loop_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->feedback);
    Py_CLEAR(self->server);

    return 0;
}

static void SineLoop_dealloc(SineLoop *self)
{
    pyo_GC_UNTRACK(self);
    SineLoop_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *SineLoop_getServer(SineLoop *self)
{
    GET_SERVER
}

static PyObject *SineLoop_getStream(SineLoop *self)
{
    GET_STREAM
}

static PyObject *SineLoop_play(SineLoop *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *SineLoop_stop(SineLoop *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *SineLoop_setMul(SineLoop *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *SineLoop_setAdd(SineLoop *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SineLoop_setDiv(SineLoop *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *SineLoop_setSub(SineLoop *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SineLoop_multiply(SineLoop *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *SineLoop_add(SineLoop *self, PyObject *arg)
{
    ADD
}

static PyObject *SineLoop_sub(SineLoop *self, PyObject *arg)
{
    SUB
}

static PyObject *SineLoop_div(SineLoop *self, PyObject *arg)
{
    DIV
}

static PyObject *SineLoop_inplace_multiply(SineLoop *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *SineLoop_inplace_add(SineLoop *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *SineLoop_inplace_sub(SineLoop *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *SineLoop_inplace_div(SineLoop *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *SineLoop_get_mul(SineLoop *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int SineLoop_set_mul(SineLoop *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = SineLoop_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SineLoop_get_add(SineLoop *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int SineLoop_set_add(SineLoop *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = SineLoop_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SineLoop_out(SineLoop *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void SineLoop_apply_freq(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_sine_loop_set_freq(object, value, source));
}

static PyObject *SineLoop_setFreq(SineLoop *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, SineLoop_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static void SineLoop_apply_feedback(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_sine_loop_set_feedback(object, value, source));
}

static PyObject *SineLoop_setFeedback(SineLoop *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->feedback, SineLoop_apply_feedback, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *SineLoop_get_freq(SineLoop *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int SineLoop_set_freq(SineLoop *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = SineLoop_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SineLoop_get_feedback(SineLoop *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->feedback, self->dsp.feedback);
}

static int SineLoop_set_feedback(SineLoop *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete feedback.");

        return -1;
    }

    PyObject *result = SineLoop_setFeedback(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SineLoop_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *freq = NULL;
    PyObject *feedback = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"freq", "feedback", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "|OOOO",
        keywords,
        &freq,
        &feedback,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    SineLoop *self = (SineLoop *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (oscillator_error(asig_sine_loop_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(SineLoop_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef SineLoop_getset[] = {
    {"freq", (getter)SineLoop_get_freq, (setter)SineLoop_set_freq, NULL, NULL},
    {"feedback", (getter)SineLoop_get_feedback, (setter)SineLoop_set_feedback, NULL, NULL},
    {"mul", (getter)SineLoop_get_mul, (setter)SineLoop_set_mul, NULL, NULL},
    {"add", (getter)SineLoop_get_add, (setter)SineLoop_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef SineLoop_members[] = {
    {"server", T_OBJECT_EX, offsetof(SineLoop, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(SineLoop, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef SineLoop_methods[] = {
    {"getServer", (PyCFunction)SineLoop_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)SineLoop_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)SineLoop_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)SineLoop_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)SineLoop_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setFreq", (PyCFunction)SineLoop_setFreq, METH_O, "setFreq."},
    {"setFeedback", (PyCFunction)SineLoop_setFeedback, METH_O, "setFeedback."},
    {"setMul", (PyCFunction)SineLoop_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)SineLoop_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)SineLoop_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)SineLoop_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot SineLoopType_slots[] = {
    {Py_tp_dealloc, SineLoop_dealloc},
    {Py_tp_traverse, SineLoop_traverse},
    {Py_tp_clear, SineLoop_clear},
    {Py_tp_methods, SineLoop_methods},
    {Py_tp_members, SineLoop_members},
    {Py_tp_getset, SineLoop_getset},
    {Py_tp_new, SineLoop_new},
    {Py_nb_add, SineLoop_add},
    {Py_nb_subtract, SineLoop_sub},
    {Py_nb_multiply, SineLoop_multiply},
    {Py_nb_true_divide, SineLoop_div},
    {Py_nb_inplace_add, SineLoop_inplace_add},
    {Py_nb_inplace_subtract, SineLoop_inplace_sub},
    {Py_nb_inplace_multiply, SineLoop_inplace_multiply},
    {Py_nb_inplace_true_divide, SineLoop_inplace_div},
    {Py_tp_doc, "SineLoop native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec SineLoopType_spec = {
    "_pyo.SineLoop_base", sizeof(SineLoop), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, SineLoopType_slots
};

PyTypeObject *PyoCreateSineLoopType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SineLoopType_spec, NULL);
}

/* Python owners and concrete native Osc state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter freq;
    AsigParameter phase;
    TableStream *table;
    asig_osc dsp;
} Osc;

static void Osc_compute(Osc *self)
{
    asig_osc_process(&self->dsp);
}

static int Osc_traverse(Osc *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->phase.object);
    Py_VISIT(self->phase.stream);
    Py_VISIT(self->table);

    return 0;
}

static int Osc_clear(Osc *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_osc_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->phase);
    Py_CLEAR(self->table);
    Py_CLEAR(self->server);

    return 0;
}

static void Osc_dealloc(Osc *self)
{
    pyo_GC_UNTRACK(self);
    Osc_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Osc_getServer(Osc *self)
{
    GET_SERVER
}

static PyObject *Osc_getStream(Osc *self)
{
    GET_STREAM
}

static PyObject *Osc_play(Osc *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Osc_stop(Osc *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Osc_setMul(Osc *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Osc_setAdd(Osc *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Osc_setDiv(Osc *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Osc_setSub(Osc *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Osc_multiply(Osc *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Osc_add(Osc *self, PyObject *arg)
{
    ADD
}

static PyObject *Osc_sub(Osc *self, PyObject *arg)
{
    SUB
}

static PyObject *Osc_div(Osc *self, PyObject *arg)
{
    DIV
}

static PyObject *Osc_inplace_multiply(Osc *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Osc_inplace_add(Osc *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Osc_inplace_sub(Osc *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Osc_inplace_div(Osc *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Osc_get_mul(Osc *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Osc_set_mul(Osc *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Osc_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Osc_get_add(Osc *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Osc_set_add(Osc *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Osc_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Osc_out(Osc *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Osc_apply_freq(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_osc_set_freq(object, value, source));
}

static PyObject *Osc_setFreq(Osc *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, Osc_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static void Osc_apply_phase(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_osc_set_phase(object, value, source));
}

static PyObject *Osc_setPhase(Osc *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->phase, Osc_apply_phase, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Osc_getTable(Osc *self)
{
    return Py_NewRef(self->table);
}

static PyObject *Osc_setTable(Osc *self, PyObject *arg)
{
    TableStream *next = Asig_GetTable(arg);
    if (!next)
    {
        return NULL;
    }

    if (oscillator_error(asig_osc_set_table(&self->dsp, next->core)) < 0)
    {
        Py_DECREF(next);

        return NULL;
    }

    Py_XSETREF(self->table, next);

    Py_RETURN_NONE;
}

static PyObject *Osc_setInterp(Osc *self, PyObject *arg)
{
    int value;
    if (oscillator_integer(arg, &value, 1) < 0 ||
        oscillator_error(asig_osc_set_interp(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Osc_get_freq(Osc *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int Osc_set_freq(Osc *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = Osc_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Osc_get_phase(Osc *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->phase, self->dsp.phase);
}

static int Osc_set_phase(Osc *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete phase.");

        return -1;
    }

    PyObject *result = Osc_setPhase(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Osc_get_table(Osc *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->table);
}

static int Osc_set_table(Osc *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete table.");

        return -1;
    }

    PyObject *result = Osc_setTable(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Osc_get_interp(Osc *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.interp);
}

static int Osc_set_interp(Osc *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete interp.");

        return -1;
    }

    PyObject *result = Osc_setInterp(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Osc_reset(Osc *self)
{
    asig_osc_reset(&self->dsp);

    Py_RETURN_NONE;
}

static PyObject *Osc_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *table = NULL;
    PyObject *freq = NULL;
    PyObject *phase = NULL;
    int interp = 2;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"table", "freq", "phase", "interp", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOiOO",
        keywords,
        &table,
        &freq,
        &phase,
        &interp,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Osc *self = (Osc *)type->tp_alloc(type, 0);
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

    if (oscillator_error(asig_osc_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->table->core,
        interp,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Osc_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (phase)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setPhase", phase);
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef Osc_getset[] = {
    {"freq", (getter)Osc_get_freq, (setter)Osc_set_freq, NULL, NULL},
    {"phase", (getter)Osc_get_phase, (setter)Osc_set_phase, NULL, NULL},
    {"table", (getter)Osc_get_table, (setter)Osc_set_table, NULL, NULL},
    {"interp", (getter)Osc_get_interp, (setter)Osc_set_interp, NULL, NULL},
    {"mul", (getter)Osc_get_mul, (setter)Osc_set_mul, NULL, NULL},
    {"add", (getter)Osc_get_add, (setter)Osc_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef Osc_members[] = {
    {"server", T_OBJECT_EX, offsetof(Osc, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Osc, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef Osc_methods[] = {
    {"getTable", (PyCFunction)Osc_getTable, METH_NOARGS, "getTable."},
    {"getServer", (PyCFunction)Osc_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Osc_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Osc_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)Osc_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)Osc_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setTable", (PyCFunction)Osc_setTable, METH_O, "setTable."},
    {"setFreq", (PyCFunction)Osc_setFreq, METH_O, "setFreq."},
    {"setPhase", (PyCFunction)Osc_setPhase, METH_O, "setPhase."},
    {"setInterp", (PyCFunction)Osc_setInterp, METH_O, "setInterp."},
    {"reset", (PyCFunction)Osc_reset, METH_NOARGS, "reset."},
    {"setMul", (PyCFunction)Osc_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Osc_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)Osc_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)Osc_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot OscType_slots[] = {
    {Py_tp_dealloc, Osc_dealloc},
    {Py_tp_traverse, Osc_traverse},
    {Py_tp_clear, Osc_clear},
    {Py_tp_methods, Osc_methods},
    {Py_tp_members, Osc_members},
    {Py_tp_getset, Osc_getset},
    {Py_tp_new, Osc_new},
    {Py_nb_add, Osc_add},
    {Py_nb_subtract, Osc_sub},
    {Py_nb_multiply, Osc_multiply},
    {Py_nb_true_divide, Osc_div},
    {Py_nb_inplace_add, Osc_inplace_add},
    {Py_nb_inplace_subtract, Osc_inplace_sub},
    {Py_nb_inplace_multiply, Osc_inplace_multiply},
    {Py_nb_inplace_true_divide, Osc_inplace_div},
    {Py_tp_doc, "Osc native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec OscType_spec = {
    "_pyo.Osc_base", sizeof(Osc), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, OscType_slots
};

PyTypeObject *PyoCreateOscType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &OscType_spec, NULL);
}

/* Python owners and concrete native OscLoop state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter freq;
    AsigParameter feedback;
    TableStream *table;
    asig_osc_loop dsp;
} OscLoop;

static void OscLoop_compute(OscLoop *self)
{
    asig_osc_loop_process(&self->dsp);
}

static int OscLoop_traverse(OscLoop *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->feedback.object);
    Py_VISIT(self->feedback.stream);
    Py_VISIT(self->table);

    return 0;
}

static int OscLoop_clear(OscLoop *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_osc_loop_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->feedback);
    Py_CLEAR(self->table);
    Py_CLEAR(self->server);

    return 0;
}

static void OscLoop_dealloc(OscLoop *self)
{
    pyo_GC_UNTRACK(self);
    OscLoop_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *OscLoop_getServer(OscLoop *self)
{
    GET_SERVER
}

static PyObject *OscLoop_getStream(OscLoop *self)
{
    GET_STREAM
}

static PyObject *OscLoop_play(OscLoop *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *OscLoop_stop(OscLoop *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *OscLoop_setMul(OscLoop *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *OscLoop_setAdd(OscLoop *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *OscLoop_setDiv(OscLoop *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *OscLoop_setSub(OscLoop *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *OscLoop_multiply(OscLoop *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *OscLoop_add(OscLoop *self, PyObject *arg)
{
    ADD
}

static PyObject *OscLoop_sub(OscLoop *self, PyObject *arg)
{
    SUB
}

static PyObject *OscLoop_div(OscLoop *self, PyObject *arg)
{
    DIV
}

static PyObject *OscLoop_inplace_multiply(OscLoop *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *OscLoop_inplace_add(OscLoop *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *OscLoop_inplace_sub(OscLoop *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *OscLoop_inplace_div(OscLoop *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *OscLoop_get_mul(OscLoop *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int OscLoop_set_mul(OscLoop *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = OscLoop_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *OscLoop_get_add(OscLoop *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int OscLoop_set_add(OscLoop *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = OscLoop_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *OscLoop_out(OscLoop *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void OscLoop_apply_freq(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_osc_loop_set_freq(object, value, source));
}

static PyObject *OscLoop_setFreq(OscLoop *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, OscLoop_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static void OscLoop_apply_feedback(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_osc_loop_set_feedback(object, value, source));
}

static PyObject *OscLoop_setFeedback(OscLoop *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->feedback, OscLoop_apply_feedback, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *OscLoop_getTable(OscLoop *self)
{
    return Py_NewRef(self->table);
}

static PyObject *OscLoop_setTable(OscLoop *self, PyObject *arg)
{
    TableStream *next = Asig_GetTable(arg);
    if (!next)
    {
        return NULL;
    }

    if (oscillator_error(asig_osc_loop_set_table(&self->dsp, next->core)) < 0)
    {
        Py_DECREF(next);

        return NULL;
    }

    Py_XSETREF(self->table, next);

    Py_RETURN_NONE;
}

static PyObject *OscLoop_get_freq(OscLoop *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int OscLoop_set_freq(OscLoop *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = OscLoop_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *OscLoop_get_feedback(OscLoop *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->feedback, self->dsp.feedback);
}

static int OscLoop_set_feedback(OscLoop *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete feedback.");

        return -1;
    }

    PyObject *result = OscLoop_setFeedback(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *OscLoop_get_table(OscLoop *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->table);
}

static int OscLoop_set_table(OscLoop *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete table.");

        return -1;
    }

    PyObject *result = OscLoop_setTable(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *OscLoop_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *table = NULL;
    PyObject *freq = NULL;
    PyObject *feedback = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"table", "freq", "feedback", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOO",
        keywords,
        &table,
        &freq,
        &feedback,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    OscLoop *self = (OscLoop *)type->tp_alloc(type, 0);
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

    if (oscillator_error(asig_osc_loop_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->table->core,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(OscLoop_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef OscLoop_getset[] = {
    {"freq", (getter)OscLoop_get_freq, (setter)OscLoop_set_freq, NULL, NULL},
    {"feedback", (getter)OscLoop_get_feedback, (setter)OscLoop_set_feedback, NULL, NULL},
    {"table", (getter)OscLoop_get_table, (setter)OscLoop_set_table, NULL, NULL},
    {"mul", (getter)OscLoop_get_mul, (setter)OscLoop_set_mul, NULL, NULL},
    {"add", (getter)OscLoop_get_add, (setter)OscLoop_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef OscLoop_members[] = {
    {"server", T_OBJECT_EX, offsetof(OscLoop, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(OscLoop, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef OscLoop_methods[] = {
    {"getTable", (PyCFunction)OscLoop_getTable, METH_NOARGS, "getTable."},
    {"getServer", (PyCFunction)OscLoop_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)OscLoop_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)OscLoop_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)OscLoop_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)OscLoop_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setTable", (PyCFunction)OscLoop_setTable, METH_O, "setTable."},
    {"setFreq", (PyCFunction)OscLoop_setFreq, METH_O, "setFreq."},
    {"setFeedback", (PyCFunction)OscLoop_setFeedback, METH_O, "setFeedback."},
    {"setMul", (PyCFunction)OscLoop_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)OscLoop_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)OscLoop_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)OscLoop_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot OscLoopType_slots[] = {
    {Py_tp_dealloc, OscLoop_dealloc},
    {Py_tp_traverse, OscLoop_traverse},
    {Py_tp_clear, OscLoop_clear},
    {Py_tp_methods, OscLoop_methods},
    {Py_tp_members, OscLoop_members},
    {Py_tp_getset, OscLoop_getset},
    {Py_tp_new, OscLoop_new},
    {Py_nb_add, OscLoop_add},
    {Py_nb_subtract, OscLoop_sub},
    {Py_nb_multiply, OscLoop_multiply},
    {Py_nb_true_divide, OscLoop_div},
    {Py_nb_inplace_add, OscLoop_inplace_add},
    {Py_nb_inplace_subtract, OscLoop_inplace_sub},
    {Py_nb_inplace_multiply, OscLoop_inplace_multiply},
    {Py_nb_inplace_true_divide, OscLoop_inplace_div},
    {Py_tp_doc, "OscLoop native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec OscLoopType_spec = {
    "_pyo.OscLoop_base", sizeof(OscLoop), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, OscLoopType_slots
};

PyTypeObject *PyoCreateOscLoopType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &OscLoopType_spec, NULL);
}

/* Python owners and concrete native OscTrig state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter freq;
    AsigParameter phase;
    AsigParameter trig;
    TableStream *table;
    asig_osc_trig dsp;
} OscTrig;

static void OscTrig_compute(OscTrig *self)
{
    asig_osc_trig_process(&self->dsp);
}

static int OscTrig_traverse(OscTrig *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->phase.object);
    Py_VISIT(self->phase.stream);
    Py_VISIT(self->trig.object);
    Py_VISIT(self->trig.stream);
    Py_VISIT(self->table);

    return 0;
}

static int OscTrig_clear(OscTrig *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_osc_trig_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->phase);
    Asig_ClearParameter(&self->trig);
    Py_CLEAR(self->table);
    Py_CLEAR(self->server);

    return 0;
}

static void OscTrig_dealloc(OscTrig *self)
{
    pyo_GC_UNTRACK(self);
    OscTrig_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *OscTrig_getServer(OscTrig *self)
{
    GET_SERVER
}

static PyObject *OscTrig_getStream(OscTrig *self)
{
    GET_STREAM
}

static PyObject *OscTrig_play(OscTrig *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *OscTrig_stop(OscTrig *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *OscTrig_setMul(OscTrig *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *OscTrig_setAdd(OscTrig *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *OscTrig_setDiv(OscTrig *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *OscTrig_setSub(OscTrig *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *OscTrig_multiply(OscTrig *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *OscTrig_add(OscTrig *self, PyObject *arg)
{
    ADD
}

static PyObject *OscTrig_sub(OscTrig *self, PyObject *arg)
{
    SUB
}

static PyObject *OscTrig_div(OscTrig *self, PyObject *arg)
{
    DIV
}

static PyObject *OscTrig_inplace_multiply(OscTrig *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *OscTrig_inplace_add(OscTrig *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *OscTrig_inplace_sub(OscTrig *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *OscTrig_inplace_div(OscTrig *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *OscTrig_get_mul(OscTrig *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int OscTrig_set_mul(OscTrig *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = OscTrig_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *OscTrig_get_add(OscTrig *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int OscTrig_set_add(OscTrig *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = OscTrig_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *OscTrig_out(OscTrig *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void OscTrig_apply_freq(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_osc_trig_set_freq(object, value, source));
}

static PyObject *OscTrig_setFreq(OscTrig *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, OscTrig_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static void OscTrig_apply_phase(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_osc_trig_set_phase(object, value, source));
}

static PyObject *OscTrig_setPhase(OscTrig *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->phase, OscTrig_apply_phase, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *OscTrig_setTrig(OscTrig *self, PyObject *arg)
{
    Stream *stream = Asig_GetStream(arg, self->dsp.base.bufsize);
    if (!stream)
    {
        return NULL;
    }

    if (oscillator_error(asig_osc_trig_set_trig(&self->dsp, stream->core)) < 0)
    {
        Py_DECREF(stream);

        return NULL;
    }

    AsigParameter next = {Py_NewRef(arg), stream};
    Asig_ClearParameter(&self->trig);
    self->trig = next;

    Py_RETURN_NONE;
}

static PyObject *OscTrig_getTable(OscTrig *self)
{
    return Py_NewRef(self->table);
}

static PyObject *OscTrig_setTable(OscTrig *self, PyObject *arg)
{
    TableStream *next = Asig_GetTable(arg);
    if (!next)
    {
        return NULL;
    }

    if (oscillator_error(asig_osc_trig_set_table(&self->dsp, next->core)) < 0)
    {
        Py_DECREF(next);

        return NULL;
    }

    Py_XSETREF(self->table, next);

    Py_RETURN_NONE;
}

static PyObject *OscTrig_setInterp(OscTrig *self, PyObject *arg)
{
    int value;
    if (oscillator_integer(arg, &value, 1) < 0 ||
        oscillator_error(asig_osc_trig_set_interp(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *OscTrig_get_freq(OscTrig *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int OscTrig_set_freq(OscTrig *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = OscTrig_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *OscTrig_get_phase(OscTrig *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->phase, self->dsp.phase);
}

static int OscTrig_set_phase(OscTrig *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete phase.");

        return -1;
    }

    PyObject *result = OscTrig_setPhase(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *OscTrig_get_trig(OscTrig *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->trig.object);
}

static int OscTrig_set_trig(OscTrig *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trig.");

        return -1;
    }

    PyObject *result = OscTrig_setTrig(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *OscTrig_get_table(OscTrig *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->table);
}

static int OscTrig_set_table(OscTrig *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete table.");

        return -1;
    }

    PyObject *result = OscTrig_setTable(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *OscTrig_get_interp(OscTrig *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.interp);
}

static int OscTrig_set_interp(OscTrig *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete interp.");

        return -1;
    }

    PyObject *result = OscTrig_setInterp(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *OscTrig_reset(OscTrig *self)
{
    asig_osc_trig_reset(&self->dsp);

    Py_RETURN_NONE;
}

static PyObject *OscTrig_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *table = NULL;
    PyObject *trig = NULL;
    PyObject *freq = NULL;
    PyObject *phase = NULL;
    int interp = 2;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"table", "trig", "freq", "phase", "interp", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO|OOiOO",
        keywords,
        &table,
        &trig,
        &freq,
        &phase,
        &interp,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    OscTrig *self = (OscTrig *)type->tp_alloc(type, 0);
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

    self->trig.stream = Asig_GetStream(trig, asig_server_get_buffer_size(&((Server *)self->server)->dsp));
    if (!self->trig.stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->trig.object = Py_NewRef(trig);
    if (oscillator_error(asig_osc_trig_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->table->core,
        self->trig.stream->core,
        interp,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(OscTrig_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (phase)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setPhase", phase);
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef OscTrig_getset[] = {
    {"freq", (getter)OscTrig_get_freq, (setter)OscTrig_set_freq, NULL, NULL},
    {"phase", (getter)OscTrig_get_phase, (setter)OscTrig_set_phase, NULL, NULL},
    {"trig", (getter)OscTrig_get_trig, (setter)OscTrig_set_trig, NULL, NULL},
    {"table", (getter)OscTrig_get_table, (setter)OscTrig_set_table, NULL, NULL},
    {"interp", (getter)OscTrig_get_interp, (setter)OscTrig_set_interp, NULL, NULL},
    {"mul", (getter)OscTrig_get_mul, (setter)OscTrig_set_mul, NULL, NULL},
    {"add", (getter)OscTrig_get_add, (setter)OscTrig_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef OscTrig_members[] = {
    {"server", T_OBJECT_EX, offsetof(OscTrig, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(OscTrig, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef OscTrig_methods[] = {
    {"getTable", (PyCFunction)OscTrig_getTable, METH_NOARGS, "getTable."},
    {"getServer", (PyCFunction)OscTrig_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)OscTrig_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)OscTrig_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)OscTrig_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)OscTrig_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setTable", (PyCFunction)OscTrig_setTable, METH_O, "setTable."},
    {"setTrig", (PyCFunction)OscTrig_setTrig, METH_O, "setTrig."},
    {"setFreq", (PyCFunction)OscTrig_setFreq, METH_O, "setFreq."},
    {"setPhase", (PyCFunction)OscTrig_setPhase, METH_O, "setPhase."},
    {"setInterp", (PyCFunction)OscTrig_setInterp, METH_O, "setInterp."},
    {"reset", (PyCFunction)OscTrig_reset, METH_NOARGS, "reset."},
    {"setMul", (PyCFunction)OscTrig_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)OscTrig_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)OscTrig_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)OscTrig_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot OscTrigType_slots[] = {
    {Py_tp_dealloc, OscTrig_dealloc},
    {Py_tp_traverse, OscTrig_traverse},
    {Py_tp_clear, OscTrig_clear},
    {Py_tp_methods, OscTrig_methods},
    {Py_tp_members, OscTrig_members},
    {Py_tp_getset, OscTrig_getset},
    {Py_tp_new, OscTrig_new},
    {Py_nb_add, OscTrig_add},
    {Py_nb_subtract, OscTrig_sub},
    {Py_nb_multiply, OscTrig_multiply},
    {Py_nb_true_divide, OscTrig_div},
    {Py_nb_inplace_add, OscTrig_inplace_add},
    {Py_nb_inplace_subtract, OscTrig_inplace_sub},
    {Py_nb_inplace_multiply, OscTrig_inplace_multiply},
    {Py_nb_inplace_true_divide, OscTrig_inplace_div},
    {Py_tp_doc, "OscTrig native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec OscTrigType_spec = {
    "_pyo.OscTrig_base", sizeof(OscTrig), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, OscTrigType_slots
};

PyTypeObject *PyoCreateOscTrigType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &OscTrigType_spec, NULL);
}

/* Python owners and concrete native Phasor state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter freq;
    AsigParameter phase;
    asig_phasor dsp;
} Phasor;

static void Phasor_compute(Phasor *self)
{
    asig_phasor_process(&self->dsp);
}

static int Phasor_traverse(Phasor *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->phase.object);
    Py_VISIT(self->phase.stream);

    return 0;
}

static int Phasor_clear(Phasor *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_phasor_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->phase);
    Py_CLEAR(self->server);

    return 0;
}

static void Phasor_dealloc(Phasor *self)
{
    pyo_GC_UNTRACK(self);
    Phasor_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Phasor_getServer(Phasor *self)
{
    GET_SERVER
}

static PyObject *Phasor_getStream(Phasor *self)
{
    GET_STREAM
}

static PyObject *Phasor_play(Phasor *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Phasor_stop(Phasor *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Phasor_setMul(Phasor *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Phasor_setAdd(Phasor *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Phasor_setDiv(Phasor *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Phasor_setSub(Phasor *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Phasor_multiply(Phasor *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Phasor_add(Phasor *self, PyObject *arg)
{
    ADD
}

static PyObject *Phasor_sub(Phasor *self, PyObject *arg)
{
    SUB
}

static PyObject *Phasor_div(Phasor *self, PyObject *arg)
{
    DIV
}

static PyObject *Phasor_inplace_multiply(Phasor *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Phasor_inplace_add(Phasor *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Phasor_inplace_sub(Phasor *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Phasor_inplace_div(Phasor *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Phasor_get_mul(Phasor *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Phasor_set_mul(Phasor *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Phasor_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Phasor_get_add(Phasor *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Phasor_set_add(Phasor *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Phasor_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Phasor_out(Phasor *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Phasor_apply_freq(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_phasor_set_freq(object, value, source));
}

static PyObject *Phasor_setFreq(Phasor *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, Phasor_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static void Phasor_apply_phase(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_phasor_set_phase(object, value, source));
}

static PyObject *Phasor_setPhase(Phasor *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->phase, Phasor_apply_phase, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Phasor_get_freq(Phasor *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int Phasor_set_freq(Phasor *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = Phasor_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Phasor_get_phase(Phasor *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->phase, self->dsp.phase);
}

static int Phasor_set_phase(Phasor *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete phase.");

        return -1;
    }

    PyObject *result = Phasor_setPhase(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Phasor_reset(Phasor *self)
{
    asig_phasor_reset(&self->dsp);

    Py_RETURN_NONE;
}

static PyObject *Phasor_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *freq = NULL;
    PyObject *phase = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"freq", "phase", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "|OOOO",
        keywords,
        &freq,
        &phase,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Phasor *self = (Phasor *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (oscillator_error(asig_phasor_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Phasor_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (phase)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setPhase", phase);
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef Phasor_getset[] = {
    {"freq", (getter)Phasor_get_freq, (setter)Phasor_set_freq, NULL, NULL},
    {"phase", (getter)Phasor_get_phase, (setter)Phasor_set_phase, NULL, NULL},
    {"mul", (getter)Phasor_get_mul, (setter)Phasor_set_mul, NULL, NULL},
    {"add", (getter)Phasor_get_add, (setter)Phasor_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef Phasor_members[] = {
    {"server", T_OBJECT_EX, offsetof(Phasor, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Phasor, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef Phasor_methods[] = {
    {"getServer", (PyCFunction)Phasor_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Phasor_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Phasor_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)Phasor_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)Phasor_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setFreq", (PyCFunction)Phasor_setFreq, METH_O, "setFreq."},
    {"setPhase", (PyCFunction)Phasor_setPhase, METH_O, "setPhase."},
    {"reset", (PyCFunction)Phasor_reset, METH_NOARGS, "reset."},
    {"setMul", (PyCFunction)Phasor_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Phasor_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)Phasor_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)Phasor_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot PhasorType_slots[] = {
    {Py_tp_dealloc, Phasor_dealloc},
    {Py_tp_traverse, Phasor_traverse},
    {Py_tp_clear, Phasor_clear},
    {Py_tp_methods, Phasor_methods},
    {Py_tp_members, Phasor_members},
    {Py_tp_getset, Phasor_getset},
    {Py_tp_new, Phasor_new},
    {Py_nb_add, Phasor_add},
    {Py_nb_subtract, Phasor_sub},
    {Py_nb_multiply, Phasor_multiply},
    {Py_nb_true_divide, Phasor_div},
    {Py_nb_inplace_add, Phasor_inplace_add},
    {Py_nb_inplace_subtract, Phasor_inplace_sub},
    {Py_nb_inplace_multiply, Phasor_inplace_multiply},
    {Py_nb_inplace_true_divide, Phasor_inplace_div},
    {Py_tp_doc, "Phasor native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec PhasorType_spec = {
    "_pyo.Phasor_base", sizeof(Phasor), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, PhasorType_slots
};

PyTypeObject *PyoCreatePhasorType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &PhasorType_spec, NULL);
}

/* Python owners and concrete native Pointer state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter index;
    TableStream *table;
    asig_pointer dsp;
} Pointer;

static void Pointer_compute(Pointer *self)
{
    asig_pointer_process(&self->dsp);
}

static int Pointer_traverse(Pointer *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->index.object);
    Py_VISIT(self->index.stream);
    Py_VISIT(self->table);

    return 0;
}

static int Pointer_clear(Pointer *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_pointer_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->index);
    Py_CLEAR(self->table);
    Py_CLEAR(self->server);

    return 0;
}

static void Pointer_dealloc(Pointer *self)
{
    pyo_GC_UNTRACK(self);
    Pointer_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Pointer_getServer(Pointer *self)
{
    GET_SERVER
}

static PyObject *Pointer_getStream(Pointer *self)
{
    GET_STREAM
}

static PyObject *Pointer_play(Pointer *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Pointer_stop(Pointer *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Pointer_setMul(Pointer *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Pointer_setAdd(Pointer *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Pointer_setDiv(Pointer *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Pointer_setSub(Pointer *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Pointer_multiply(Pointer *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Pointer_add(Pointer *self, PyObject *arg)
{
    ADD
}

static PyObject *Pointer_sub(Pointer *self, PyObject *arg)
{
    SUB
}

static PyObject *Pointer_div(Pointer *self, PyObject *arg)
{
    DIV
}

static PyObject *Pointer_inplace_multiply(Pointer *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Pointer_inplace_add(Pointer *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Pointer_inplace_sub(Pointer *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Pointer_inplace_div(Pointer *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Pointer_get_mul(Pointer *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Pointer_set_mul(Pointer *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Pointer_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Pointer_get_add(Pointer *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Pointer_set_add(Pointer *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Pointer_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Pointer_out(Pointer *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Pointer_setIndex(Pointer *self, PyObject *arg)
{
    Stream *stream = Asig_GetStream(arg, self->dsp.base.bufsize);
    if (!stream)
    {
        return NULL;
    }

    if (oscillator_error(asig_pointer_set_index(&self->dsp, stream->core)) < 0)
    {
        Py_DECREF(stream);

        return NULL;
    }

    AsigParameter next = {Py_NewRef(arg), stream};
    Asig_ClearParameter(&self->index);
    self->index = next;

    Py_RETURN_NONE;
}

static PyObject *Pointer_getTable(Pointer *self)
{
    return Py_NewRef(self->table);
}

static PyObject *Pointer_setTable(Pointer *self, PyObject *arg)
{
    TableStream *next = Asig_GetTable(arg);
    if (!next)
    {
        return NULL;
    }

    if (oscillator_error(asig_pointer_set_table(&self->dsp, next->core)) < 0)
    {
        Py_DECREF(next);

        return NULL;
    }

    Py_XSETREF(self->table, next);

    Py_RETURN_NONE;
}

static PyObject *Pointer_get_index(Pointer *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->index.object);
}

static int Pointer_set_index(Pointer *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete index.");

        return -1;
    }

    PyObject *result = Pointer_setIndex(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Pointer_get_table(Pointer *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->table);
}

static int Pointer_set_table(Pointer *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete table.");

        return -1;
    }

    PyObject *result = Pointer_setTable(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Pointer_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *table = NULL;
    PyObject *index = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"table", "index", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO|OO",
        keywords,
        &table,
        &index,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Pointer *self = (Pointer *)type->tp_alloc(type, 0);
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

    self->index.stream = Asig_GetStream(index, asig_server_get_buffer_size(&((Server *)self->server)->dsp));
    if (!self->index.stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->index.object = Py_NewRef(index);
    if (oscillator_error(asig_pointer_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->table->core,
        self->index.stream->core,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Pointer_compute));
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef Pointer_getset[] = {
    {"index", (getter)Pointer_get_index, (setter)Pointer_set_index, NULL, NULL},
    {"table", (getter)Pointer_get_table, (setter)Pointer_set_table, NULL, NULL},
    {"mul", (getter)Pointer_get_mul, (setter)Pointer_set_mul, NULL, NULL},
    {"add", (getter)Pointer_get_add, (setter)Pointer_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef Pointer_members[] = {
    {"server", T_OBJECT_EX, offsetof(Pointer, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Pointer, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef Pointer_methods[] = {
    {"getTable", (PyCFunction)Pointer_getTable, METH_NOARGS, "getTable."},
    {"getServer", (PyCFunction)Pointer_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Pointer_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Pointer_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)Pointer_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)Pointer_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setTable", (PyCFunction)Pointer_setTable, METH_O, "setTable."},
    {"setIndex", (PyCFunction)Pointer_setIndex, METH_O, "setIndex."},
    {"setMul", (PyCFunction)Pointer_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Pointer_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)Pointer_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)Pointer_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot PointerType_slots[] = {
    {Py_tp_dealloc, Pointer_dealloc},
    {Py_tp_traverse, Pointer_traverse},
    {Py_tp_clear, Pointer_clear},
    {Py_tp_methods, Pointer_methods},
    {Py_tp_members, Pointer_members},
    {Py_tp_getset, Pointer_getset},
    {Py_tp_new, Pointer_new},
    {Py_nb_add, Pointer_add},
    {Py_nb_subtract, Pointer_sub},
    {Py_nb_multiply, Pointer_multiply},
    {Py_nb_true_divide, Pointer_div},
    {Py_nb_inplace_add, Pointer_inplace_add},
    {Py_nb_inplace_subtract, Pointer_inplace_sub},
    {Py_nb_inplace_multiply, Pointer_inplace_multiply},
    {Py_nb_inplace_true_divide, Pointer_inplace_div},
    {Py_tp_doc, "Pointer native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec PointerType_spec = {
    "_pyo.Pointer_base", sizeof(Pointer), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, PointerType_slots
};

PyTypeObject *PyoCreatePointerType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &PointerType_spec, NULL);
}

/* Python owners and concrete native Pointer2 state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter index;
    TableStream *table;
    asig_pointer2 dsp;
} Pointer2;

static void Pointer2_compute(Pointer2 *self)
{
    asig_pointer2_process(&self->dsp);
}

static int Pointer2_traverse(Pointer2 *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->index.object);
    Py_VISIT(self->index.stream);
    Py_VISIT(self->table);

    return 0;
}

static int Pointer2_clear(Pointer2 *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_pointer2_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->index);
    Py_CLEAR(self->table);
    Py_CLEAR(self->server);

    return 0;
}

static void Pointer2_dealloc(Pointer2 *self)
{
    pyo_GC_UNTRACK(self);
    Pointer2_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Pointer2_getServer(Pointer2 *self)
{
    GET_SERVER
}

static PyObject *Pointer2_getStream(Pointer2 *self)
{
    GET_STREAM
}

static PyObject *Pointer2_play(Pointer2 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Pointer2_stop(Pointer2 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Pointer2_setMul(Pointer2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Pointer2_setAdd(Pointer2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Pointer2_setDiv(Pointer2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Pointer2_setSub(Pointer2 *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Pointer2_multiply(Pointer2 *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Pointer2_add(Pointer2 *self, PyObject *arg)
{
    ADD
}

static PyObject *Pointer2_sub(Pointer2 *self, PyObject *arg)
{
    SUB
}

static PyObject *Pointer2_div(Pointer2 *self, PyObject *arg)
{
    DIV
}

static PyObject *Pointer2_inplace_multiply(Pointer2 *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Pointer2_inplace_add(Pointer2 *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Pointer2_inplace_sub(Pointer2 *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Pointer2_inplace_div(Pointer2 *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Pointer2_get_mul(Pointer2 *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Pointer2_set_mul(Pointer2 *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Pointer2_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Pointer2_get_add(Pointer2 *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Pointer2_set_add(Pointer2 *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Pointer2_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Pointer2_out(Pointer2 *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Pointer2_setIndex(Pointer2 *self, PyObject *arg)
{
    Stream *stream = Asig_GetStream(arg, self->dsp.base.bufsize);
    if (!stream)
    {
        return NULL;
    }

    if (oscillator_error(asig_pointer2_set_index(&self->dsp, stream->core)) < 0)
    {
        Py_DECREF(stream);

        return NULL;
    }

    AsigParameter next = {Py_NewRef(arg), stream};
    Asig_ClearParameter(&self->index);
    self->index = next;

    Py_RETURN_NONE;
}

static PyObject *Pointer2_getTable(Pointer2 *self)
{
    return Py_NewRef(self->table);
}

static PyObject *Pointer2_setTable(Pointer2 *self, PyObject *arg)
{
    TableStream *next = Asig_GetTable(arg);
    if (!next)
    {
        return NULL;
    }

    if (oscillator_error(asig_pointer2_set_table(&self->dsp, next->core)) < 0)
    {
        Py_DECREF(next);

        return NULL;
    }

    Py_XSETREF(self->table, next);

    Py_RETURN_NONE;
}

static PyObject *Pointer2_setInterp(Pointer2 *self, PyObject *arg)
{
    int value;
    if (oscillator_integer(arg, &value, 1) < 0 ||
        oscillator_error(asig_pointer2_set_interp(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Pointer2_setAutoSmooth(Pointer2 *self, PyObject *arg)
{
    int value;
    if (oscillator_integer(arg, &value, 1) < 0 ||
        oscillator_error(asig_pointer2_set_autosmooth(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Pointer2_get_index(Pointer2 *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->index.object);
}

static int Pointer2_set_index(Pointer2 *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete index.");

        return -1;
    }

    PyObject *result = Pointer2_setIndex(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Pointer2_get_table(Pointer2 *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->table);
}

static int Pointer2_set_table(Pointer2 *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete table.");

        return -1;
    }

    PyObject *result = Pointer2_setTable(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Pointer2_get_interp(Pointer2 *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.interp);
}

static int Pointer2_set_interp(Pointer2 *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete interp.");

        return -1;
    }

    PyObject *result = Pointer2_setInterp(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Pointer2_get_autosmooth(Pointer2 *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.autosmooth);
}

static int Pointer2_set_autosmooth(Pointer2 *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete autosmooth.");

        return -1;
    }

    PyObject *result = Pointer2_setAutoSmooth(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Pointer2_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *table = NULL;
    PyObject *index = NULL;
    int interp = 4;
    int autosmooth = 1;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"table", "index", "interp", "autosmooth", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO|iiOO",
        keywords,
        &table,
        &index,
        &interp,
        &autosmooth,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Pointer2 *self = (Pointer2 *)type->tp_alloc(type, 0);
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

    self->index.stream = Asig_GetStream(index, asig_server_get_buffer_size(&((Server *)self->server)->dsp));
    if (!self->index.stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->index.object = Py_NewRef(index);
    if (oscillator_error(asig_pointer2_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->table->core,
        self->index.stream->core,
        interp,
        autosmooth,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Pointer2_compute));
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef Pointer2_getset[] = {
    {"index", (getter)Pointer2_get_index, (setter)Pointer2_set_index, NULL, NULL},
    {"table", (getter)Pointer2_get_table, (setter)Pointer2_set_table, NULL, NULL},
    {"interp", (getter)Pointer2_get_interp, (setter)Pointer2_set_interp, NULL, NULL},
    {"autosmooth", (getter)Pointer2_get_autosmooth, (setter)Pointer2_set_autosmooth, NULL, NULL},
    {"mul", (getter)Pointer2_get_mul, (setter)Pointer2_set_mul, NULL, NULL},
    {"add", (getter)Pointer2_get_add, (setter)Pointer2_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef Pointer2_members[] = {
    {"server", T_OBJECT_EX, offsetof(Pointer2, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Pointer2, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef Pointer2_methods[] = {
    {"getTable", (PyCFunction)Pointer2_getTable, METH_NOARGS, "getTable."},
    {"getServer", (PyCFunction)Pointer2_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Pointer2_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Pointer2_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)Pointer2_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)Pointer2_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setTable", (PyCFunction)Pointer2_setTable, METH_O, "setTable."},
    {"setIndex", (PyCFunction)Pointer2_setIndex, METH_O, "setIndex."},
    {"setInterp", (PyCFunction)Pointer2_setInterp, METH_O, "setInterp."},
    {"setAutoSmooth", (PyCFunction)Pointer2_setAutoSmooth, METH_O, "setAutoSmooth."},
    {"setMul", (PyCFunction)Pointer2_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Pointer2_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)Pointer2_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)Pointer2_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot Pointer2Type_slots[] = {
    {Py_tp_dealloc, Pointer2_dealloc},
    {Py_tp_traverse, Pointer2_traverse},
    {Py_tp_clear, Pointer2_clear},
    {Py_tp_methods, Pointer2_methods},
    {Py_tp_members, Pointer2_members},
    {Py_tp_getset, Pointer2_getset},
    {Py_tp_new, Pointer2_new},
    {Py_nb_add, Pointer2_add},
    {Py_nb_subtract, Pointer2_sub},
    {Py_nb_multiply, Pointer2_multiply},
    {Py_nb_true_divide, Pointer2_div},
    {Py_nb_inplace_add, Pointer2_inplace_add},
    {Py_nb_inplace_subtract, Pointer2_inplace_sub},
    {Py_nb_inplace_multiply, Pointer2_inplace_multiply},
    {Py_nb_inplace_true_divide, Pointer2_inplace_div},
    {Py_tp_doc, "Pointer2 native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec Pointer2Type_spec = {
    "_pyo.Pointer2_base", sizeof(Pointer2), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, Pointer2Type_slots
};

PyTypeObject *PyoCreatePointer2Type(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &Pointer2Type_spec, NULL);
}

/* Python owners and concrete native TableIndex state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter index;
    TableStream *table;
    asig_table_index dsp;
} TableIndex;

static void TableIndex_compute(TableIndex *self)
{
    asig_table_index_process(&self->dsp);
}

static int TableIndex_traverse(TableIndex *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->index.object);
    Py_VISIT(self->index.stream);
    Py_VISIT(self->table);

    return 0;
}

static int TableIndex_clear(TableIndex *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_table_index_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->index);
    Py_CLEAR(self->table);
    Py_CLEAR(self->server);

    return 0;
}

static void TableIndex_dealloc(TableIndex *self)
{
    pyo_GC_UNTRACK(self);
    TableIndex_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *TableIndex_getServer(TableIndex *self)
{
    GET_SERVER
}

static PyObject *TableIndex_getStream(TableIndex *self)
{
    GET_STREAM
}

static PyObject *TableIndex_play(TableIndex *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *TableIndex_stop(TableIndex *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *TableIndex_setMul(TableIndex *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *TableIndex_setAdd(TableIndex *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *TableIndex_setDiv(TableIndex *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *TableIndex_setSub(TableIndex *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *TableIndex_multiply(TableIndex *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *TableIndex_add(TableIndex *self, PyObject *arg)
{
    ADD
}

static PyObject *TableIndex_sub(TableIndex *self, PyObject *arg)
{
    SUB
}

static PyObject *TableIndex_div(TableIndex *self, PyObject *arg)
{
    DIV
}

static PyObject *TableIndex_inplace_multiply(TableIndex *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *TableIndex_inplace_add(TableIndex *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *TableIndex_inplace_sub(TableIndex *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *TableIndex_inplace_div(TableIndex *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *TableIndex_get_mul(TableIndex *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int TableIndex_set_mul(TableIndex *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TableIndex_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TableIndex_get_add(TableIndex *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int TableIndex_set_add(TableIndex *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TableIndex_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TableIndex_out(TableIndex *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *TableIndex_setIndex(TableIndex *self, PyObject *arg)
{
    Stream *stream = Asig_GetStream(arg, self->dsp.base.bufsize);
    if (!stream)
    {
        return NULL;
    }

    if (oscillator_error(asig_table_index_set_index(&self->dsp, stream->core)) < 0)
    {
        Py_DECREF(stream);

        return NULL;
    }

    AsigParameter next = {Py_NewRef(arg), stream};
    Asig_ClearParameter(&self->index);
    self->index = next;

    Py_RETURN_NONE;
}

static PyObject *TableIndex_getTable(TableIndex *self)
{
    return Py_NewRef(self->table);
}

static PyObject *TableIndex_setTable(TableIndex *self, PyObject *arg)
{
    TableStream *next = Asig_GetTable(arg);
    if (!next)
    {
        return NULL;
    }

    if (oscillator_error(asig_table_index_set_table(&self->dsp, next->core)) < 0)
    {
        Py_DECREF(next);

        return NULL;
    }

    Py_XSETREF(self->table, next);

    Py_RETURN_NONE;
}

static PyObject *TableIndex_get_index(TableIndex *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->index.object);
}

static int TableIndex_set_index(TableIndex *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete index.");

        return -1;
    }

    PyObject *result = TableIndex_setIndex(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TableIndex_get_table(TableIndex *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->table);
}

static int TableIndex_set_table(TableIndex *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete table.");

        return -1;
    }

    PyObject *result = TableIndex_setTable(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TableIndex_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *table = NULL;
    PyObject *index = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"table", "index", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO|OO",
        keywords,
        &table,
        &index,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    TableIndex *self = (TableIndex *)type->tp_alloc(type, 0);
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

    self->index.stream = Asig_GetStream(index, asig_server_get_buffer_size(&((Server *)self->server)->dsp));
    if (!self->index.stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->index.object = Py_NewRef(index);
    if (oscillator_error(asig_table_index_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->table->core,
        self->index.stream->core,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TableIndex_compute));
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef TableIndex_getset[] = {
    {"index", (getter)TableIndex_get_index, (setter)TableIndex_set_index, NULL, NULL},
    {"table", (getter)TableIndex_get_table, (setter)TableIndex_set_table, NULL, NULL},
    {"mul", (getter)TableIndex_get_mul, (setter)TableIndex_set_mul, NULL, NULL},
    {"add", (getter)TableIndex_get_add, (setter)TableIndex_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef TableIndex_members[] = {
    {"server", T_OBJECT_EX, offsetof(TableIndex, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(TableIndex, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef TableIndex_methods[] = {
    {"getTable", (PyCFunction)TableIndex_getTable, METH_NOARGS, "getTable."},
    {"getServer", (PyCFunction)TableIndex_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)TableIndex_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)TableIndex_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)TableIndex_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)TableIndex_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setTable", (PyCFunction)TableIndex_setTable, METH_O, "setTable."},
    {"setIndex", (PyCFunction)TableIndex_setIndex, METH_O, "setIndex."},
    {"setMul", (PyCFunction)TableIndex_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)TableIndex_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)TableIndex_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)TableIndex_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot TableIndexType_slots[] = {
    {Py_tp_dealloc, TableIndex_dealloc},
    {Py_tp_traverse, TableIndex_traverse},
    {Py_tp_clear, TableIndex_clear},
    {Py_tp_methods, TableIndex_methods},
    {Py_tp_members, TableIndex_members},
    {Py_tp_getset, TableIndex_getset},
    {Py_tp_new, TableIndex_new},
    {Py_nb_add, TableIndex_add},
    {Py_nb_subtract, TableIndex_sub},
    {Py_nb_multiply, TableIndex_multiply},
    {Py_nb_true_divide, TableIndex_div},
    {Py_nb_inplace_add, TableIndex_inplace_add},
    {Py_nb_inplace_subtract, TableIndex_inplace_sub},
    {Py_nb_inplace_multiply, TableIndex_inplace_multiply},
    {Py_nb_inplace_true_divide, TableIndex_inplace_div},
    {Py_tp_doc, "TableIndex native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec TableIndexType_spec = {
    "_pyo.TableIndex_base", sizeof(TableIndex), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, TableIndexType_slots
};

PyTypeObject *PyoCreateTableIndexType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TableIndexType_spec, NULL);
}

/* Python owners and concrete native Lookup state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter index;
    TableStream *table;
    asig_lookup dsp;
} Lookup;

static void Lookup_compute(Lookup *self)
{
    asig_lookup_process(&self->dsp);
}

static int Lookup_traverse(Lookup *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->index.object);
    Py_VISIT(self->index.stream);
    Py_VISIT(self->table);

    return 0;
}

static int Lookup_clear(Lookup *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_lookup_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->index);
    Py_CLEAR(self->table);
    Py_CLEAR(self->server);

    return 0;
}

static void Lookup_dealloc(Lookup *self)
{
    pyo_GC_UNTRACK(self);
    Lookup_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Lookup_getServer(Lookup *self)
{
    GET_SERVER
}

static PyObject *Lookup_getStream(Lookup *self)
{
    GET_STREAM
}

static PyObject *Lookup_play(Lookup *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Lookup_stop(Lookup *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Lookup_setMul(Lookup *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Lookup_setAdd(Lookup *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Lookup_setDiv(Lookup *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Lookup_setSub(Lookup *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Lookup_multiply(Lookup *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Lookup_add(Lookup *self, PyObject *arg)
{
    ADD
}

static PyObject *Lookup_sub(Lookup *self, PyObject *arg)
{
    SUB
}

static PyObject *Lookup_div(Lookup *self, PyObject *arg)
{
    DIV
}

static PyObject *Lookup_inplace_multiply(Lookup *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Lookup_inplace_add(Lookup *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Lookup_inplace_sub(Lookup *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Lookup_inplace_div(Lookup *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Lookup_get_mul(Lookup *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Lookup_set_mul(Lookup *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Lookup_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Lookup_get_add(Lookup *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Lookup_set_add(Lookup *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Lookup_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Lookup_out(Lookup *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Lookup_setIndex(Lookup *self, PyObject *arg)
{
    Stream *stream = Asig_GetStream(arg, self->dsp.base.bufsize);
    if (!stream)
    {
        return NULL;
    }

    if (oscillator_error(asig_lookup_set_index(&self->dsp, stream->core)) < 0)
    {
        Py_DECREF(stream);

        return NULL;
    }

    AsigParameter next = {Py_NewRef(arg), stream};
    Asig_ClearParameter(&self->index);
    self->index = next;

    Py_RETURN_NONE;
}

static PyObject *Lookup_getTable(Lookup *self)
{
    return Py_NewRef(self->table);
}

static PyObject *Lookup_setTable(Lookup *self, PyObject *arg)
{
    TableStream *next = Asig_GetTable(arg);
    if (!next)
    {
        return NULL;
    }

    if (oscillator_error(asig_lookup_set_table(&self->dsp, next->core)) < 0)
    {
        Py_DECREF(next);

        return NULL;
    }

    Py_XSETREF(self->table, next);

    Py_RETURN_NONE;
}

static PyObject *Lookup_get_index(Lookup *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->index.object);
}

static int Lookup_set_index(Lookup *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete index.");

        return -1;
    }

    PyObject *result = Lookup_setIndex(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Lookup_get_table(Lookup *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->table);
}

static int Lookup_set_table(Lookup *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete table.");

        return -1;
    }

    PyObject *result = Lookup_setTable(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Lookup_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *table = NULL;
    PyObject *index = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"table", "index", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO|OO",
        keywords,
        &table,
        &index,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Lookup *self = (Lookup *)type->tp_alloc(type, 0);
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

    self->index.stream = Asig_GetStream(index, asig_server_get_buffer_size(&((Server *)self->server)->dsp));
    if (!self->index.stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->index.object = Py_NewRef(index);
    if (oscillator_error(asig_lookup_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->table->core,
        self->index.stream->core,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Lookup_compute));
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef Lookup_getset[] = {
    {"index", (getter)Lookup_get_index, (setter)Lookup_set_index, NULL, NULL},
    {"table", (getter)Lookup_get_table, (setter)Lookup_set_table, NULL, NULL},
    {"mul", (getter)Lookup_get_mul, (setter)Lookup_set_mul, NULL, NULL},
    {"add", (getter)Lookup_get_add, (setter)Lookup_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef Lookup_members[] = {
    {"server", T_OBJECT_EX, offsetof(Lookup, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Lookup, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef Lookup_methods[] = {
    {"getTable", (PyCFunction)Lookup_getTable, METH_NOARGS, "getTable."},
    {"getServer", (PyCFunction)Lookup_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Lookup_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Lookup_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)Lookup_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)Lookup_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setTable", (PyCFunction)Lookup_setTable, METH_O, "setTable."},
    {"setIndex", (PyCFunction)Lookup_setIndex, METH_O, "setIndex."},
    {"setMul", (PyCFunction)Lookup_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Lookup_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)Lookup_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)Lookup_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot LookupType_slots[] = {
    {Py_tp_dealloc, Lookup_dealloc},
    {Py_tp_traverse, Lookup_traverse},
    {Py_tp_clear, Lookup_clear},
    {Py_tp_methods, Lookup_methods},
    {Py_tp_members, Lookup_members},
    {Py_tp_getset, Lookup_getset},
    {Py_tp_new, Lookup_new},
    {Py_nb_add, Lookup_add},
    {Py_nb_subtract, Lookup_sub},
    {Py_nb_multiply, Lookup_multiply},
    {Py_nb_true_divide, Lookup_div},
    {Py_nb_inplace_add, Lookup_inplace_add},
    {Py_nb_inplace_subtract, Lookup_inplace_sub},
    {Py_nb_inplace_multiply, Lookup_inplace_multiply},
    {Py_nb_inplace_true_divide, Lookup_inplace_div},
    {Py_tp_doc, "Lookup native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec LookupType_spec = {
    "_pyo.Lookup_base", sizeof(Lookup), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, LookupType_slots
};

PyTypeObject *PyoCreateLookupType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &LookupType_spec, NULL);
}

/* Python owners and concrete native Pulsar state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter freq;
    AsigParameter phase;
    AsigParameter frac;
    TableStream *table;
    TableStream *env;
    asig_pulsar dsp;
} Pulsar;

static void Pulsar_compute(Pulsar *self)
{
    asig_pulsar_process(&self->dsp);
}

static int Pulsar_traverse(Pulsar *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->phase.object);
    Py_VISIT(self->phase.stream);
    Py_VISIT(self->frac.object);
    Py_VISIT(self->frac.stream);
    Py_VISIT(self->table);
    Py_VISIT(self->env);

    return 0;
}

static int Pulsar_clear(Pulsar *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_pulsar_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->phase);
    Asig_ClearParameter(&self->frac);
    Py_CLEAR(self->table);
    Py_CLEAR(self->env);
    Py_CLEAR(self->server);

    return 0;
}

static void Pulsar_dealloc(Pulsar *self)
{
    pyo_GC_UNTRACK(self);
    Pulsar_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Pulsar_getServer(Pulsar *self)
{
    GET_SERVER
}

static PyObject *Pulsar_getStream(Pulsar *self)
{
    GET_STREAM
}

static PyObject *Pulsar_play(Pulsar *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Pulsar_stop(Pulsar *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Pulsar_setMul(Pulsar *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Pulsar_setAdd(Pulsar *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Pulsar_setDiv(Pulsar *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Pulsar_setSub(Pulsar *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Pulsar_multiply(Pulsar *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Pulsar_add(Pulsar *self, PyObject *arg)
{
    ADD
}

static PyObject *Pulsar_sub(Pulsar *self, PyObject *arg)
{
    SUB
}

static PyObject *Pulsar_div(Pulsar *self, PyObject *arg)
{
    DIV
}

static PyObject *Pulsar_inplace_multiply(Pulsar *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Pulsar_inplace_add(Pulsar *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Pulsar_inplace_sub(Pulsar *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Pulsar_inplace_div(Pulsar *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Pulsar_get_mul(Pulsar *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Pulsar_set_mul(Pulsar *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Pulsar_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Pulsar_get_add(Pulsar *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Pulsar_set_add(Pulsar *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Pulsar_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Pulsar_out(Pulsar *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Pulsar_apply_freq(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_pulsar_set_freq(object, value, source));
}

static PyObject *Pulsar_setFreq(Pulsar *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, Pulsar_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static void Pulsar_apply_phase(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_pulsar_set_phase(object, value, source));
}

static PyObject *Pulsar_setPhase(Pulsar *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->phase, Pulsar_apply_phase, &self->dsp, self->dsp.base.bufsize);
}

static void Pulsar_apply_frac(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_pulsar_set_frac(object, value, source));
}

static PyObject *Pulsar_setFrac(Pulsar *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->frac, Pulsar_apply_frac, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Pulsar_getTable(Pulsar *self)
{
    return Py_NewRef(self->table);
}

static PyObject *Pulsar_setTable(Pulsar *self, PyObject *arg)
{
    TableStream *next = Asig_GetTable(arg);
    if (!next)
    {
        return NULL;
    }

    if (oscillator_error(asig_pulsar_set_table(&self->dsp, next->core)) < 0)
    {
        Py_DECREF(next);

        return NULL;
    }

    Py_XSETREF(self->table, next);

    Py_RETURN_NONE;
}

static PyObject *Pulsar_getEnv(Pulsar *self)
{
    return Py_NewRef(self->env);
}

static PyObject *Pulsar_setEnv(Pulsar *self, PyObject *arg)
{
    TableStream *next = Asig_GetTable(arg);
    if (!next)
    {
        return NULL;
    }

    if (oscillator_error(asig_pulsar_set_env(&self->dsp, next->core)) < 0)
    {
        Py_DECREF(next);

        return NULL;
    }

    Py_XSETREF(self->env, next);

    Py_RETURN_NONE;
}

static PyObject *Pulsar_setInterp(Pulsar *self, PyObject *arg)
{
    int value;
    if (oscillator_integer(arg, &value, 1) < 0 ||
        oscillator_error(asig_pulsar_set_interp(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Pulsar_get_freq(Pulsar *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int Pulsar_set_freq(Pulsar *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = Pulsar_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Pulsar_get_phase(Pulsar *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->phase, self->dsp.phase);
}

static int Pulsar_set_phase(Pulsar *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete phase.");

        return -1;
    }

    PyObject *result = Pulsar_setPhase(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Pulsar_get_frac(Pulsar *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->frac, self->dsp.frac);
}

static int Pulsar_set_frac(Pulsar *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete frac.");

        return -1;
    }

    PyObject *result = Pulsar_setFrac(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Pulsar_get_table(Pulsar *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->table);
}

static int Pulsar_set_table(Pulsar *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete table.");

        return -1;
    }

    PyObject *result = Pulsar_setTable(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Pulsar_get_env(Pulsar *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->env);
}

static int Pulsar_set_env(Pulsar *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete env.");

        return -1;
    }

    PyObject *result = Pulsar_setEnv(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Pulsar_get_interp(Pulsar *self, void *closure)
{
    (void)closure;

    return PyLong_FromLong(self->dsp.interp);
}

static int Pulsar_set_interp(Pulsar *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete interp.");

        return -1;
    }

    PyObject *result = Pulsar_setInterp(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Pulsar_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *table = NULL;
    PyObject *env = NULL;
    PyObject *freq = NULL;
    PyObject *frac = NULL;
    PyObject *phase = NULL;
    int interp = 2;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"table", "env", "freq", "frac", "phase", "interp", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO|OOOiOO",
        keywords,
        &table,
        &env,
        &freq,
        &frac,
        &phase,
        &interp,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Pulsar *self = (Pulsar *)type->tp_alloc(type, 0);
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

    self->env = Asig_GetTable(env);
    if (!self->env)
    {
        Py_DECREF(self);

        return NULL;
    }

    if (oscillator_error(asig_pulsar_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->table->core,
        self->env->core,
        interp,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Pulsar_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (phase)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setPhase", phase);
    }

    if (frac)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFrac", frac);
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef Pulsar_getset[] = {
    {"freq", (getter)Pulsar_get_freq, (setter)Pulsar_set_freq, NULL, NULL},
    {"phase", (getter)Pulsar_get_phase, (setter)Pulsar_set_phase, NULL, NULL},
    {"frac", (getter)Pulsar_get_frac, (setter)Pulsar_set_frac, NULL, NULL},
    {"table", (getter)Pulsar_get_table, (setter)Pulsar_set_table, NULL, NULL},
    {"env", (getter)Pulsar_get_env, (setter)Pulsar_set_env, NULL, NULL},
    {"interp", (getter)Pulsar_get_interp, (setter)Pulsar_set_interp, NULL, NULL},
    {"mul", (getter)Pulsar_get_mul, (setter)Pulsar_set_mul, NULL, NULL},
    {"add", (getter)Pulsar_get_add, (setter)Pulsar_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef Pulsar_members[] = {
    {"server", T_OBJECT_EX, offsetof(Pulsar, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Pulsar, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef Pulsar_methods[] = {
    {"getTable", (PyCFunction)Pulsar_getTable, METH_NOARGS, "getTable."},
    {"getEnv", (PyCFunction)Pulsar_getEnv, METH_NOARGS, "getEnv."},
    {"getServer", (PyCFunction)Pulsar_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Pulsar_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Pulsar_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)Pulsar_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)Pulsar_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setTable", (PyCFunction)Pulsar_setTable, METH_O, "setTable."},
    {"setEnv", (PyCFunction)Pulsar_setEnv, METH_O, "setEnv."},
    {"setFreq", (PyCFunction)Pulsar_setFreq, METH_O, "setFreq."},
    {"setPhase", (PyCFunction)Pulsar_setPhase, METH_O, "setPhase."},
    {"setFrac", (PyCFunction)Pulsar_setFrac, METH_O, "setFrac."},
    {"setInterp", (PyCFunction)Pulsar_setInterp, METH_O, "setInterp."},
    {"setMul", (PyCFunction)Pulsar_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Pulsar_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)Pulsar_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)Pulsar_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot PulsarType_slots[] = {
    {Py_tp_dealloc, Pulsar_dealloc},
    {Py_tp_traverse, Pulsar_traverse},
    {Py_tp_clear, Pulsar_clear},
    {Py_tp_methods, Pulsar_methods},
    {Py_tp_members, Pulsar_members},
    {Py_tp_getset, Pulsar_getset},
    {Py_tp_new, Pulsar_new},
    {Py_nb_add, Pulsar_add},
    {Py_nb_subtract, Pulsar_sub},
    {Py_nb_multiply, Pulsar_multiply},
    {Py_nb_true_divide, Pulsar_div},
    {Py_nb_inplace_add, Pulsar_inplace_add},
    {Py_nb_inplace_subtract, Pulsar_inplace_sub},
    {Py_nb_inplace_multiply, Pulsar_inplace_multiply},
    {Py_nb_inplace_true_divide, Pulsar_inplace_div},
    {Py_tp_doc, "Pulsar native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec PulsarType_spec = {
    "_pyo.Pulsar_base", sizeof(Pulsar), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, PulsarType_slots
};

PyTypeObject *PyoCreatePulsarType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &PulsarType_spec, NULL);
}

/* Python owners and concrete native Fm state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter car;
    AsigParameter ratio;
    AsigParameter index;
    asig_fm dsp;
} Fm;

static void Fm_compute(Fm *self)
{
    asig_fm_process(&self->dsp);
}

static int Fm_traverse(Fm *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->car.object);
    Py_VISIT(self->car.stream);
    Py_VISIT(self->ratio.object);
    Py_VISIT(self->ratio.stream);
    Py_VISIT(self->index.object);
    Py_VISIT(self->index.stream);

    return 0;
}

static int Fm_clear(Fm *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_fm_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->car);
    Asig_ClearParameter(&self->ratio);
    Asig_ClearParameter(&self->index);
    Py_CLEAR(self->server);

    return 0;
}

static void Fm_dealloc(Fm *self)
{
    pyo_GC_UNTRACK(self);
    Fm_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Fm_getServer(Fm *self)
{
    GET_SERVER
}

static PyObject *Fm_getStream(Fm *self)
{
    GET_STREAM
}

static PyObject *Fm_play(Fm *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Fm_stop(Fm *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Fm_setMul(Fm *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Fm_setAdd(Fm *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Fm_setDiv(Fm *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Fm_setSub(Fm *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Fm_multiply(Fm *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Fm_add(Fm *self, PyObject *arg)
{
    ADD
}

static PyObject *Fm_sub(Fm *self, PyObject *arg)
{
    SUB
}

static PyObject *Fm_div(Fm *self, PyObject *arg)
{
    DIV
}

static PyObject *Fm_inplace_multiply(Fm *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Fm_inplace_add(Fm *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Fm_inplace_sub(Fm *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Fm_inplace_div(Fm *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Fm_get_mul(Fm *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Fm_set_mul(Fm *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Fm_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Fm_get_add(Fm *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Fm_set_add(Fm *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Fm_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Fm_out(Fm *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Fm_apply_car(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_fm_set_car(object, value, source));
}

static PyObject *Fm_setCarrier(Fm *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->car, Fm_apply_car, &self->dsp, self->dsp.base.bufsize);
}

static void Fm_apply_ratio(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_fm_set_ratio(object, value, source));
}

static PyObject *Fm_setRatio(Fm *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->ratio, Fm_apply_ratio, &self->dsp, self->dsp.base.bufsize);
}

static void Fm_apply_index(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_fm_set_index(object, value, source));
}

static PyObject *Fm_setIndex(Fm *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->index, Fm_apply_index, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Fm_get_car(Fm *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->car, self->dsp.car);
}

static int Fm_set_car(Fm *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete car.");

        return -1;
    }

    PyObject *result = Fm_setCarrier(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Fm_get_ratio(Fm *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->ratio, self->dsp.ratio);
}

static int Fm_set_ratio(Fm *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete ratio.");

        return -1;
    }

    PyObject *result = Fm_setRatio(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Fm_get_index(Fm *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->index, self->dsp.index);
}

static int Fm_set_index(Fm *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete index.");

        return -1;
    }

    PyObject *result = Fm_setIndex(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Fm_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *car = NULL;
    PyObject *ratio = NULL;
    PyObject *index = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"carrier", "ratio", "index", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "|OOOOO",
        keywords,
        &car,
        &ratio,
        &index,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Fm *self = (Fm *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (oscillator_error(asig_fm_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Fm_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (car)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setCarrier", car);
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef Fm_getset[] = {
    {"carrier", (getter)Fm_get_car, (setter)Fm_set_car, NULL, NULL},
    {"car", (getter)Fm_get_car, (setter)Fm_set_car, NULL, NULL},
    {"ratio", (getter)Fm_get_ratio, (setter)Fm_set_ratio, NULL, NULL},
    {"index", (getter)Fm_get_index, (setter)Fm_set_index, NULL, NULL},
    {"mul", (getter)Fm_get_mul, (setter)Fm_set_mul, NULL, NULL},
    {"add", (getter)Fm_get_add, (setter)Fm_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef Fm_members[] = {
    {"server", T_OBJECT_EX, offsetof(Fm, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Fm, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef Fm_methods[] = {
    {"getServer", (PyCFunction)Fm_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Fm_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Fm_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)Fm_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)Fm_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setCarrier", (PyCFunction)Fm_setCarrier, METH_O, "setCarrier."},
    {"setRatio", (PyCFunction)Fm_setRatio, METH_O, "setRatio."},
    {"setIndex", (PyCFunction)Fm_setIndex, METH_O, "setIndex."},
    {"setMul", (PyCFunction)Fm_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Fm_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)Fm_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)Fm_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot FmType_slots[] = {
    {Py_tp_dealloc, Fm_dealloc},
    {Py_tp_traverse, Fm_traverse},
    {Py_tp_clear, Fm_clear},
    {Py_tp_methods, Fm_methods},
    {Py_tp_members, Fm_members},
    {Py_tp_getset, Fm_getset},
    {Py_tp_new, Fm_new},
    {Py_nb_add, Fm_add},
    {Py_nb_subtract, Fm_sub},
    {Py_nb_multiply, Fm_multiply},
    {Py_nb_true_divide, Fm_div},
    {Py_nb_inplace_add, Fm_inplace_add},
    {Py_nb_inplace_subtract, Fm_inplace_sub},
    {Py_nb_inplace_multiply, Fm_inplace_multiply},
    {Py_nb_inplace_true_divide, Fm_inplace_div},
    {Py_tp_doc, "Fm native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec FmType_spec = {
    "_pyo.Fm_base", sizeof(Fm), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, FmType_slots
};

PyTypeObject *PyoCreateFmType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &FmType_spec, NULL);
}

/* Python owners and concrete native CrossFm state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter car;
    AsigParameter ratio;
    AsigParameter ind1;
    AsigParameter ind2;
    asig_cross_fm dsp;
} CrossFm;

static void CrossFm_compute(CrossFm *self)
{
    asig_cross_fm_process(&self->dsp);
}

static int CrossFm_traverse(CrossFm *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->car.object);
    Py_VISIT(self->car.stream);
    Py_VISIT(self->ratio.object);
    Py_VISIT(self->ratio.stream);
    Py_VISIT(self->ind1.object);
    Py_VISIT(self->ind1.stream);
    Py_VISIT(self->ind2.object);
    Py_VISIT(self->ind2.stream);

    return 0;
}

static int CrossFm_clear(CrossFm *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_cross_fm_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->car);
    Asig_ClearParameter(&self->ratio);
    Asig_ClearParameter(&self->ind1);
    Asig_ClearParameter(&self->ind2);
    Py_CLEAR(self->server);

    return 0;
}

static void CrossFm_dealloc(CrossFm *self)
{
    pyo_GC_UNTRACK(self);
    CrossFm_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *CrossFm_getServer(CrossFm *self)
{
    GET_SERVER
}

static PyObject *CrossFm_getStream(CrossFm *self)
{
    GET_STREAM
}

static PyObject *CrossFm_play(CrossFm *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *CrossFm_stop(CrossFm *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *CrossFm_setMul(CrossFm *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *CrossFm_setAdd(CrossFm *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *CrossFm_setDiv(CrossFm *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *CrossFm_setSub(CrossFm *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *CrossFm_multiply(CrossFm *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *CrossFm_add(CrossFm *self, PyObject *arg)
{
    ADD
}

static PyObject *CrossFm_sub(CrossFm *self, PyObject *arg)
{
    SUB
}

static PyObject *CrossFm_div(CrossFm *self, PyObject *arg)
{
    DIV
}

static PyObject *CrossFm_inplace_multiply(CrossFm *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *CrossFm_inplace_add(CrossFm *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *CrossFm_inplace_sub(CrossFm *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *CrossFm_inplace_div(CrossFm *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *CrossFm_get_mul(CrossFm *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int CrossFm_set_mul(CrossFm *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = CrossFm_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *CrossFm_get_add(CrossFm *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int CrossFm_set_add(CrossFm *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = CrossFm_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *CrossFm_out(CrossFm *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void CrossFm_apply_car(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_cross_fm_set_car(object, value, source));
}

static PyObject *CrossFm_setCarrier(CrossFm *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->car, CrossFm_apply_car, &self->dsp, self->dsp.base.bufsize);
}

static void CrossFm_apply_ratio(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_cross_fm_set_ratio(object, value, source));
}

static PyObject *CrossFm_setRatio(CrossFm *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->ratio, CrossFm_apply_ratio, &self->dsp, self->dsp.base.bufsize);
}

static void CrossFm_apply_ind1(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_cross_fm_set_ind1(object, value, source));
}

static PyObject *CrossFm_setInd1(CrossFm *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->ind1, CrossFm_apply_ind1, &self->dsp, self->dsp.base.bufsize);
}

static void CrossFm_apply_ind2(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_cross_fm_set_ind2(object, value, source));
}

static PyObject *CrossFm_setInd2(CrossFm *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->ind2, CrossFm_apply_ind2, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *CrossFm_get_car(CrossFm *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->car, self->dsp.car);
}

static int CrossFm_set_car(CrossFm *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete car.");

        return -1;
    }

    PyObject *result = CrossFm_setCarrier(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *CrossFm_get_ratio(CrossFm *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->ratio, self->dsp.ratio);
}

static int CrossFm_set_ratio(CrossFm *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete ratio.");

        return -1;
    }

    PyObject *result = CrossFm_setRatio(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *CrossFm_get_ind1(CrossFm *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->ind1, self->dsp.ind1);
}

static int CrossFm_set_ind1(CrossFm *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete ind1.");

        return -1;
    }

    PyObject *result = CrossFm_setInd1(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *CrossFm_get_ind2(CrossFm *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->ind2, self->dsp.ind2);
}

static int CrossFm_set_ind2(CrossFm *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete ind2.");

        return -1;
    }

    PyObject *result = CrossFm_setInd2(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *CrossFm_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *car = NULL;
    PyObject *ratio = NULL;
    PyObject *ind1 = NULL;
    PyObject *ind2 = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"carrier", "ratio", "ind1", "ind2", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "|OOOOOO",
        keywords,
        &car,
        &ratio,
        &ind1,
        &ind2,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    CrossFm *self = (CrossFm *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (oscillator_error(asig_cross_fm_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(CrossFm_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (car)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setCarrier", car);
    }

    if (ratio)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setRatio", ratio);
    }

    if (ind1)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setInd1", ind1);
    }

    if (ind2)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setInd2", ind2);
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef CrossFm_getset[] = {
    {"carrier", (getter)CrossFm_get_car, (setter)CrossFm_set_car, NULL, NULL},
    {"car", (getter)CrossFm_get_car, (setter)CrossFm_set_car, NULL, NULL},
    {"ratio", (getter)CrossFm_get_ratio, (setter)CrossFm_set_ratio, NULL, NULL},
    {"ind1", (getter)CrossFm_get_ind1, (setter)CrossFm_set_ind1, NULL, NULL},
    {"ind2", (getter)CrossFm_get_ind2, (setter)CrossFm_set_ind2, NULL, NULL},
    {"mul", (getter)CrossFm_get_mul, (setter)CrossFm_set_mul, NULL, NULL},
    {"add", (getter)CrossFm_get_add, (setter)CrossFm_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef CrossFm_members[] = {
    {"server", T_OBJECT_EX, offsetof(CrossFm, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(CrossFm, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef CrossFm_methods[] = {
    {"getServer", (PyCFunction)CrossFm_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)CrossFm_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)CrossFm_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)CrossFm_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)CrossFm_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setCarrier", (PyCFunction)CrossFm_setCarrier, METH_O, "setCarrier."},
    {"setRatio", (PyCFunction)CrossFm_setRatio, METH_O, "setRatio."},
    {"setInd1", (PyCFunction)CrossFm_setInd1, METH_O, "setInd1."},
    {"setInd2", (PyCFunction)CrossFm_setInd2, METH_O, "setInd2."},
    {"setMul", (PyCFunction)CrossFm_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)CrossFm_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)CrossFm_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)CrossFm_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot CrossFmType_slots[] = {
    {Py_tp_dealloc, CrossFm_dealloc},
    {Py_tp_traverse, CrossFm_traverse},
    {Py_tp_clear, CrossFm_clear},
    {Py_tp_methods, CrossFm_methods},
    {Py_tp_members, CrossFm_members},
    {Py_tp_getset, CrossFm_getset},
    {Py_tp_new, CrossFm_new},
    {Py_nb_add, CrossFm_add},
    {Py_nb_subtract, CrossFm_sub},
    {Py_nb_multiply, CrossFm_multiply},
    {Py_nb_true_divide, CrossFm_div},
    {Py_nb_inplace_add, CrossFm_inplace_add},
    {Py_nb_inplace_subtract, CrossFm_inplace_sub},
    {Py_nb_inplace_multiply, CrossFm_inplace_multiply},
    {Py_nb_inplace_true_divide, CrossFm_inplace_div},
    {Py_tp_doc, "CrossFm native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec CrossFmType_spec = {
    "_pyo.CrossFm_base", sizeof(CrossFm), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, CrossFmType_slots
};

PyTypeObject *PyoCreateCrossFmType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &CrossFmType_spec, NULL);
}

/* Python owners and concrete native Blit state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter freq;
    AsigParameter harms;
    asig_blit dsp;
} Blit;

static void Blit_compute(Blit *self)
{
    asig_blit_process(&self->dsp);
}

static int Blit_traverse(Blit *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->harms.object);
    Py_VISIT(self->harms.stream);

    return 0;
}

static int Blit_clear(Blit *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_blit_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->harms);
    Py_CLEAR(self->server);

    return 0;
}

static void Blit_dealloc(Blit *self)
{
    pyo_GC_UNTRACK(self);
    Blit_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Blit_getServer(Blit *self)
{
    GET_SERVER
}

static PyObject *Blit_getStream(Blit *self)
{
    GET_STREAM
}

static PyObject *Blit_play(Blit *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Blit_stop(Blit *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Blit_setMul(Blit *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Blit_setAdd(Blit *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Blit_setDiv(Blit *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Blit_setSub(Blit *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Blit_multiply(Blit *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Blit_add(Blit *self, PyObject *arg)
{
    ADD
}

static PyObject *Blit_sub(Blit *self, PyObject *arg)
{
    SUB
}

static PyObject *Blit_div(Blit *self, PyObject *arg)
{
    DIV
}

static PyObject *Blit_inplace_multiply(Blit *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Blit_inplace_add(Blit *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Blit_inplace_sub(Blit *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Blit_inplace_div(Blit *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Blit_get_mul(Blit *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Blit_set_mul(Blit *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Blit_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Blit_get_add(Blit *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Blit_set_add(Blit *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Blit_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Blit_out(Blit *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Blit_apply_freq(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_blit_set_freq(object, value, source));
}

static PyObject *Blit_setFreq(Blit *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, Blit_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static void Blit_apply_harms(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_blit_set_harms(object, value, source));
}

static PyObject *Blit_setHarms(Blit *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->harms, Blit_apply_harms, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Blit_get_freq(Blit *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int Blit_set_freq(Blit *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = Blit_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Blit_get_harms(Blit *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->harms, self->dsp.harms);
}

static int Blit_set_harms(Blit *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete harms.");

        return -1;
    }

    PyObject *result = Blit_setHarms(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Blit_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *freq = NULL;
    PyObject *harms = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"freq", "harms", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "|OOOO",
        keywords,
        &freq,
        &harms,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Blit *self = (Blit *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (oscillator_error(asig_blit_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Blit_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (harms)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setHarms", harms);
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef Blit_getset[] = {
    {"freq", (getter)Blit_get_freq, (setter)Blit_set_freq, NULL, NULL},
    {"harms", (getter)Blit_get_harms, (setter)Blit_set_harms, NULL, NULL},
    {"mul", (getter)Blit_get_mul, (setter)Blit_set_mul, NULL, NULL},
    {"add", (getter)Blit_get_add, (setter)Blit_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef Blit_members[] = {
    {"server", T_OBJECT_EX, offsetof(Blit, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Blit, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef Blit_methods[] = {
    {"getServer", (PyCFunction)Blit_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Blit_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Blit_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)Blit_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)Blit_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setFreq", (PyCFunction)Blit_setFreq, METH_O, "setFreq."},
    {"setHarms", (PyCFunction)Blit_setHarms, METH_O, "setHarms."},
    {"setMul", (PyCFunction)Blit_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Blit_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)Blit_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)Blit_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot BlitType_slots[] = {
    {Py_tp_dealloc, Blit_dealloc},
    {Py_tp_traverse, Blit_traverse},
    {Py_tp_clear, Blit_clear},
    {Py_tp_methods, Blit_methods},
    {Py_tp_members, Blit_members},
    {Py_tp_getset, Blit_getset},
    {Py_tp_new, Blit_new},
    {Py_nb_add, Blit_add},
    {Py_nb_subtract, Blit_sub},
    {Py_nb_multiply, Blit_multiply},
    {Py_nb_true_divide, Blit_div},
    {Py_nb_inplace_add, Blit_inplace_add},
    {Py_nb_inplace_subtract, Blit_inplace_sub},
    {Py_nb_inplace_multiply, Blit_inplace_multiply},
    {Py_nb_inplace_true_divide, Blit_inplace_div},
    {Py_tp_doc, "Blit native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec BlitType_spec = {
    "_pyo.Blit_base", sizeof(Blit), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, BlitType_slots
};

PyTypeObject *PyoCreateBlitType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &BlitType_spec, NULL);
}

/* Python owners and concrete native Rossler state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter pitch;
    AsigParameter chaos;
    asig_rossler dsp;
} Rossler;

static void Rossler_compute(Rossler *self)
{
    asig_rossler_process(&self->dsp);
}

static int Rossler_traverse(Rossler *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->pitch.object);
    Py_VISIT(self->pitch.stream);
    Py_VISIT(self->chaos.object);
    Py_VISIT(self->chaos.stream);

    return 0;
}

static int Rossler_clear(Rossler *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_rossler_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->pitch);
    Asig_ClearParameter(&self->chaos);
    Py_CLEAR(self->server);

    return 0;
}

static void Rossler_dealloc(Rossler *self)
{
    pyo_GC_UNTRACK(self);
    Rossler_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Rossler_getServer(Rossler *self)
{
    GET_SERVER
}

static PyObject *Rossler_getStream(Rossler *self)
{
    GET_STREAM
}

static PyObject *Rossler_play(Rossler *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Rossler_stop(Rossler *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Rossler_setMul(Rossler *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Rossler_setAdd(Rossler *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Rossler_setDiv(Rossler *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Rossler_setSub(Rossler *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Rossler_multiply(Rossler *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Rossler_add(Rossler *self, PyObject *arg)
{
    ADD
}

static PyObject *Rossler_sub(Rossler *self, PyObject *arg)
{
    SUB
}

static PyObject *Rossler_div(Rossler *self, PyObject *arg)
{
    DIV
}

static PyObject *Rossler_inplace_multiply(Rossler *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Rossler_inplace_add(Rossler *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Rossler_inplace_sub(Rossler *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Rossler_inplace_div(Rossler *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Rossler_get_mul(Rossler *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Rossler_set_mul(Rossler *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Rossler_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Rossler_get_add(Rossler *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Rossler_set_add(Rossler *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Rossler_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Rossler_out(Rossler *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Rossler_apply_pitch(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_rossler_set_pitch(object, value, source));
}

static PyObject *Rossler_setPitch(Rossler *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->pitch, Rossler_apply_pitch, &self->dsp, self->dsp.base.bufsize);
}

static void Rossler_apply_chaos(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_rossler_set_chaos(object, value, source));
}

static PyObject *Rossler_setChaos(Rossler *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->chaos, Rossler_apply_chaos, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Rossler_get_pitch(Rossler *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->pitch, self->dsp.pitch);
}

static int Rossler_set_pitch(Rossler *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete pitch.");

        return -1;
    }

    PyObject *result = Rossler_setPitch(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Rossler_get_chaos(Rossler *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->chaos, self->dsp.chaos);
}

static int Rossler_set_chaos(Rossler *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete chaos.");

        return -1;
    }

    PyObject *result = Rossler_setChaos(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Rossler_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *pitch = NULL;
    PyObject *chaos = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"pitch", "chaos", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "|OOOO",
        keywords,
        &pitch,
        &chaos,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Rossler *self = (Rossler *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (oscillator_error(asig_rossler_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Rossler_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (pitch)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setPitch", pitch);
    }

    if (chaos)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setChaos", chaos);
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef Rossler_getset[] = {
    {"pitch", (getter)Rossler_get_pitch, (setter)Rossler_set_pitch, NULL, NULL},
    {"chaos", (getter)Rossler_get_chaos, (setter)Rossler_set_chaos, NULL, NULL},
    {"mul", (getter)Rossler_get_mul, (setter)Rossler_set_mul, NULL, NULL},
    {"add", (getter)Rossler_get_add, (setter)Rossler_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef Rossler_members[] = {
    {"server", T_OBJECT_EX, offsetof(Rossler, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Rossler, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef Rossler_methods[] = {
    {"getServer", (PyCFunction)Rossler_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Rossler_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Rossler_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)Rossler_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)Rossler_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setPitch", (PyCFunction)Rossler_setPitch, METH_O, "setPitch."},
    {"setChaos", (PyCFunction)Rossler_setChaos, METH_O, "setChaos."},
    {"setMul", (PyCFunction)Rossler_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Rossler_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)Rossler_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)Rossler_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot RosslerType_slots[] = {
    {Py_tp_dealloc, Rossler_dealloc},
    {Py_tp_traverse, Rossler_traverse},
    {Py_tp_clear, Rossler_clear},
    {Py_tp_methods, Rossler_methods},
    {Py_tp_members, Rossler_members},
    {Py_tp_getset, Rossler_getset},
    {Py_tp_new, Rossler_new},
    {Py_nb_add, Rossler_add},
    {Py_nb_subtract, Rossler_sub},
    {Py_nb_multiply, Rossler_multiply},
    {Py_nb_true_divide, Rossler_div},
    {Py_nb_inplace_add, Rossler_inplace_add},
    {Py_nb_inplace_subtract, Rossler_inplace_sub},
    {Py_nb_inplace_multiply, Rossler_inplace_multiply},
    {Py_nb_inplace_true_divide, Rossler_inplace_div},
    {Py_tp_doc, "Rossler native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec RosslerType_spec = {
    "_pyo.Rossler_base", sizeof(Rossler), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, RosslerType_slots
};

PyTypeObject *PyoCreateRosslerType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &RosslerType_spec, NULL);
}

/* Python owners and concrete native RosslerAlt state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_rossler_alt dsp;
} RosslerAlt;

static void RosslerAlt_compute(RosslerAlt *self)
{
    asig_rossler_alt_process(&self->dsp);
}

static int RosslerAlt_traverse(RosslerAlt *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->producer);

    return 0;
}

static int RosslerAlt_clear(RosslerAlt *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_rossler_alt_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->producer);
    Py_CLEAR(self->server);

    return 0;
}

static void RosslerAlt_dealloc(RosslerAlt *self)
{
    pyo_GC_UNTRACK(self);
    RosslerAlt_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *RosslerAlt_getServer(RosslerAlt *self)
{
    GET_SERVER
}

static PyObject *RosslerAlt_getStream(RosslerAlt *self)
{
    GET_STREAM
}

static PyObject *RosslerAlt_play(RosslerAlt *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 0);
}

static PyObject *RosslerAlt_stop(RosslerAlt *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.output.base, args, kwds);
}

static PyObject *RosslerAlt_setMul(RosslerAlt *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *RosslerAlt_setAdd(RosslerAlt *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *RosslerAlt_setDiv(RosslerAlt *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *RosslerAlt_setSub(RosslerAlt *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *RosslerAlt_multiply(RosslerAlt *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *RosslerAlt_add(RosslerAlt *self, PyObject *arg)
{
    ADD
}

static PyObject *RosslerAlt_sub(RosslerAlt *self, PyObject *arg)
{
    SUB
}

static PyObject *RosslerAlt_div(RosslerAlt *self, PyObject *arg)
{
    DIV
}

static PyObject *RosslerAlt_inplace_multiply(RosslerAlt *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *RosslerAlt_inplace_add(RosslerAlt *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *RosslerAlt_inplace_sub(RosslerAlt *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *RosslerAlt_inplace_div(RosslerAlt *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *RosslerAlt_get_mul(RosslerAlt *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.output.base.mul);
}

static int RosslerAlt_set_mul(RosslerAlt *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = RosslerAlt_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *RosslerAlt_get_add(RosslerAlt *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.output.base.add);
}

static int RosslerAlt_set_add(RosslerAlt *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = RosslerAlt_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *RosslerAlt_out(RosslerAlt *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 1);
}

static PyObject *RosslerAlt_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"mainRossler", "mul", "alt", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OO",
        keywords,
        &producer,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    RosslerAlt *self = (RosslerAlt *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_ROSSLER)) ||
        ((Rossler *)producer)->server != self->server)
    {
        PyErr_SetString(PyExc_TypeError, "Expected a matching Rossler producer.");
        Py_DECREF(self);

        return NULL;
    }

    self->producer = Py_NewRef(producer);
    if (oscillator_error(asig_rossler_alt_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        &((Rossler *)producer)->dsp,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(RosslerAlt_compute));
    Stream_bindCore(self->stream, &self->dsp.output.base.stream);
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef RosslerAlt_getset[] = {
    {"mul", (getter)RosslerAlt_get_mul, (setter)RosslerAlt_set_mul, NULL, NULL},
    {"add", (getter)RosslerAlt_get_add, (setter)RosslerAlt_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef RosslerAlt_members[] = {
    {"server", T_OBJECT_EX, offsetof(RosslerAlt, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(RosslerAlt, stream), READONLY, "Stream."},
    {"mainRossler", T_OBJECT_EX, offsetof(RosslerAlt, producer), READONLY, "Producer."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef RosslerAlt_methods[] = {
    {"getServer", (PyCFunction)RosslerAlt_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)RosslerAlt_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)RosslerAlt_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)RosslerAlt_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)RosslerAlt_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setMul", (PyCFunction)RosslerAlt_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)RosslerAlt_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)RosslerAlt_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)RosslerAlt_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot RosslerAltType_slots[] = {
    {Py_tp_dealloc, RosslerAlt_dealloc},
    {Py_tp_traverse, RosslerAlt_traverse},
    {Py_tp_clear, RosslerAlt_clear},
    {Py_tp_methods, RosslerAlt_methods},
    {Py_tp_members, RosslerAlt_members},
    {Py_tp_getset, RosslerAlt_getset},
    {Py_tp_new, RosslerAlt_new},
    {Py_nb_add, RosslerAlt_add},
    {Py_nb_subtract, RosslerAlt_sub},
    {Py_nb_multiply, RosslerAlt_multiply},
    {Py_nb_true_divide, RosslerAlt_div},
    {Py_nb_inplace_add, RosslerAlt_inplace_add},
    {Py_nb_inplace_subtract, RosslerAlt_inplace_sub},
    {Py_nb_inplace_multiply, RosslerAlt_inplace_multiply},
    {Py_nb_inplace_true_divide, RosslerAlt_inplace_div},
    {Py_tp_doc, "RosslerAlt native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec RosslerAltType_spec = {
    "_pyo.RosslerAlt_base", sizeof(RosslerAlt), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, RosslerAltType_slots
};

PyTypeObject *PyoCreateRosslerAltType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &RosslerAltType_spec, NULL);
}

/* Python owners and concrete native Lorenz state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter pitch;
    AsigParameter chaos;
    asig_lorenz dsp;
} Lorenz;

static void Lorenz_compute(Lorenz *self)
{
    asig_lorenz_process(&self->dsp);
}

static int Lorenz_traverse(Lorenz *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->pitch.object);
    Py_VISIT(self->pitch.stream);
    Py_VISIT(self->chaos.object);
    Py_VISIT(self->chaos.stream);

    return 0;
}

static int Lorenz_clear(Lorenz *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_lorenz_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->pitch);
    Asig_ClearParameter(&self->chaos);
    Py_CLEAR(self->server);

    return 0;
}

static void Lorenz_dealloc(Lorenz *self)
{
    pyo_GC_UNTRACK(self);
    Lorenz_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Lorenz_getServer(Lorenz *self)
{
    GET_SERVER
}

static PyObject *Lorenz_getStream(Lorenz *self)
{
    GET_STREAM
}

static PyObject *Lorenz_play(Lorenz *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Lorenz_stop(Lorenz *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Lorenz_setMul(Lorenz *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Lorenz_setAdd(Lorenz *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Lorenz_setDiv(Lorenz *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Lorenz_setSub(Lorenz *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Lorenz_multiply(Lorenz *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Lorenz_add(Lorenz *self, PyObject *arg)
{
    ADD
}

static PyObject *Lorenz_sub(Lorenz *self, PyObject *arg)
{
    SUB
}

static PyObject *Lorenz_div(Lorenz *self, PyObject *arg)
{
    DIV
}

static PyObject *Lorenz_inplace_multiply(Lorenz *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Lorenz_inplace_add(Lorenz *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Lorenz_inplace_sub(Lorenz *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Lorenz_inplace_div(Lorenz *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Lorenz_get_mul(Lorenz *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Lorenz_set_mul(Lorenz *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Lorenz_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Lorenz_get_add(Lorenz *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Lorenz_set_add(Lorenz *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Lorenz_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Lorenz_out(Lorenz *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Lorenz_apply_pitch(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_lorenz_set_pitch(object, value, source));
}

static PyObject *Lorenz_setPitch(Lorenz *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->pitch, Lorenz_apply_pitch, &self->dsp, self->dsp.base.bufsize);
}

static void Lorenz_apply_chaos(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_lorenz_set_chaos(object, value, source));
}

static PyObject *Lorenz_setChaos(Lorenz *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->chaos, Lorenz_apply_chaos, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Lorenz_get_pitch(Lorenz *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->pitch, self->dsp.pitch);
}

static int Lorenz_set_pitch(Lorenz *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete pitch.");

        return -1;
    }

    PyObject *result = Lorenz_setPitch(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Lorenz_get_chaos(Lorenz *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->chaos, self->dsp.chaos);
}

static int Lorenz_set_chaos(Lorenz *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete chaos.");

        return -1;
    }

    PyObject *result = Lorenz_setChaos(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Lorenz_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *pitch = NULL;
    PyObject *chaos = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"pitch", "chaos", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "|OOOO",
        keywords,
        &pitch,
        &chaos,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Lorenz *self = (Lorenz *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (oscillator_error(asig_lorenz_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Lorenz_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (pitch)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setPitch", pitch);
    }

    if (chaos)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setChaos", chaos);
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef Lorenz_getset[] = {
    {"pitch", (getter)Lorenz_get_pitch, (setter)Lorenz_set_pitch, NULL, NULL},
    {"chaos", (getter)Lorenz_get_chaos, (setter)Lorenz_set_chaos, NULL, NULL},
    {"mul", (getter)Lorenz_get_mul, (setter)Lorenz_set_mul, NULL, NULL},
    {"add", (getter)Lorenz_get_add, (setter)Lorenz_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef Lorenz_members[] = {
    {"server", T_OBJECT_EX, offsetof(Lorenz, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Lorenz, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef Lorenz_methods[] = {
    {"getServer", (PyCFunction)Lorenz_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Lorenz_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Lorenz_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)Lorenz_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)Lorenz_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setPitch", (PyCFunction)Lorenz_setPitch, METH_O, "setPitch."},
    {"setChaos", (PyCFunction)Lorenz_setChaos, METH_O, "setChaos."},
    {"setMul", (PyCFunction)Lorenz_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Lorenz_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)Lorenz_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)Lorenz_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot LorenzType_slots[] = {
    {Py_tp_dealloc, Lorenz_dealloc},
    {Py_tp_traverse, Lorenz_traverse},
    {Py_tp_clear, Lorenz_clear},
    {Py_tp_methods, Lorenz_methods},
    {Py_tp_members, Lorenz_members},
    {Py_tp_getset, Lorenz_getset},
    {Py_tp_new, Lorenz_new},
    {Py_nb_add, Lorenz_add},
    {Py_nb_subtract, Lorenz_sub},
    {Py_nb_multiply, Lorenz_multiply},
    {Py_nb_true_divide, Lorenz_div},
    {Py_nb_inplace_add, Lorenz_inplace_add},
    {Py_nb_inplace_subtract, Lorenz_inplace_sub},
    {Py_nb_inplace_multiply, Lorenz_inplace_multiply},
    {Py_nb_inplace_true_divide, Lorenz_inplace_div},
    {Py_tp_doc, "Lorenz native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec LorenzType_spec = {
    "_pyo.Lorenz_base", sizeof(Lorenz), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, LorenzType_slots
};

PyTypeObject *PyoCreateLorenzType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &LorenzType_spec, NULL);
}

/* Python owners and concrete native LorenzAlt state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_lorenz_alt dsp;
} LorenzAlt;

static void LorenzAlt_compute(LorenzAlt *self)
{
    asig_lorenz_alt_process(&self->dsp);
}

static int LorenzAlt_traverse(LorenzAlt *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->producer);

    return 0;
}

static int LorenzAlt_clear(LorenzAlt *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_lorenz_alt_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->producer);
    Py_CLEAR(self->server);

    return 0;
}

static void LorenzAlt_dealloc(LorenzAlt *self)
{
    pyo_GC_UNTRACK(self);
    LorenzAlt_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *LorenzAlt_getServer(LorenzAlt *self)
{
    GET_SERVER
}

static PyObject *LorenzAlt_getStream(LorenzAlt *self)
{
    GET_STREAM
}

static PyObject *LorenzAlt_play(LorenzAlt *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 0);
}

static PyObject *LorenzAlt_stop(LorenzAlt *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.output.base, args, kwds);
}

static PyObject *LorenzAlt_setMul(LorenzAlt *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *LorenzAlt_setAdd(LorenzAlt *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *LorenzAlt_setDiv(LorenzAlt *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *LorenzAlt_setSub(LorenzAlt *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *LorenzAlt_multiply(LorenzAlt *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *LorenzAlt_add(LorenzAlt *self, PyObject *arg)
{
    ADD
}

static PyObject *LorenzAlt_sub(LorenzAlt *self, PyObject *arg)
{
    SUB
}

static PyObject *LorenzAlt_div(LorenzAlt *self, PyObject *arg)
{
    DIV
}

static PyObject *LorenzAlt_inplace_multiply(LorenzAlt *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *LorenzAlt_inplace_add(LorenzAlt *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *LorenzAlt_inplace_sub(LorenzAlt *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *LorenzAlt_inplace_div(LorenzAlt *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *LorenzAlt_get_mul(LorenzAlt *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.output.base.mul);
}

static int LorenzAlt_set_mul(LorenzAlt *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = LorenzAlt_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *LorenzAlt_get_add(LorenzAlt *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.output.base.add);
}

static int LorenzAlt_set_add(LorenzAlt *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = LorenzAlt_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *LorenzAlt_out(LorenzAlt *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 1);
}

static PyObject *LorenzAlt_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"mainLorenz", "mul", "alt", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OO",
        keywords,
        &producer,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    LorenzAlt *self = (LorenzAlt *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_LORENZ)) ||
        ((Lorenz *)producer)->server != self->server)
    {
        PyErr_SetString(PyExc_TypeError, "Expected a matching Lorenz producer.");
        Py_DECREF(self);

        return NULL;
    }

    self->producer = Py_NewRef(producer);
    if (oscillator_error(asig_lorenz_alt_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        &((Lorenz *)producer)->dsp,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(LorenzAlt_compute));
    Stream_bindCore(self->stream, &self->dsp.output.base.stream);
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef LorenzAlt_getset[] = {
    {"mul", (getter)LorenzAlt_get_mul, (setter)LorenzAlt_set_mul, NULL, NULL},
    {"add", (getter)LorenzAlt_get_add, (setter)LorenzAlt_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef LorenzAlt_members[] = {
    {"server", T_OBJECT_EX, offsetof(LorenzAlt, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(LorenzAlt, stream), READONLY, "Stream."},
    {"mainLorenz", T_OBJECT_EX, offsetof(LorenzAlt, producer), READONLY, "Producer."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef LorenzAlt_methods[] = {
    {"getServer", (PyCFunction)LorenzAlt_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)LorenzAlt_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)LorenzAlt_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)LorenzAlt_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)LorenzAlt_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setMul", (PyCFunction)LorenzAlt_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)LorenzAlt_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)LorenzAlt_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)LorenzAlt_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot LorenzAltType_slots[] = {
    {Py_tp_dealloc, LorenzAlt_dealloc},
    {Py_tp_traverse, LorenzAlt_traverse},
    {Py_tp_clear, LorenzAlt_clear},
    {Py_tp_methods, LorenzAlt_methods},
    {Py_tp_members, LorenzAlt_members},
    {Py_tp_getset, LorenzAlt_getset},
    {Py_tp_new, LorenzAlt_new},
    {Py_nb_add, LorenzAlt_add},
    {Py_nb_subtract, LorenzAlt_sub},
    {Py_nb_multiply, LorenzAlt_multiply},
    {Py_nb_true_divide, LorenzAlt_div},
    {Py_nb_inplace_add, LorenzAlt_inplace_add},
    {Py_nb_inplace_subtract, LorenzAlt_inplace_sub},
    {Py_nb_inplace_multiply, LorenzAlt_inplace_multiply},
    {Py_nb_inplace_true_divide, LorenzAlt_inplace_div},
    {Py_tp_doc, "LorenzAlt native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec LorenzAltType_spec = {
    "_pyo.LorenzAlt_base", sizeof(LorenzAlt), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, LorenzAltType_slots
};

PyTypeObject *PyoCreateLorenzAltType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &LorenzAltType_spec, NULL);
}

/* Python owners and concrete native ChenLee state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter pitch;
    AsigParameter chaos;
    asig_chen_lee dsp;
} ChenLee;

static void ChenLee_compute(ChenLee *self)
{
    asig_chen_lee_process(&self->dsp);
}

static int ChenLee_traverse(ChenLee *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->pitch.object);
    Py_VISIT(self->pitch.stream);
    Py_VISIT(self->chaos.object);
    Py_VISIT(self->chaos.stream);

    return 0;
}

static int ChenLee_clear(ChenLee *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_chen_lee_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->pitch);
    Asig_ClearParameter(&self->chaos);
    Py_CLEAR(self->server);

    return 0;
}

static void ChenLee_dealloc(ChenLee *self)
{
    pyo_GC_UNTRACK(self);
    ChenLee_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *ChenLee_getServer(ChenLee *self)
{
    GET_SERVER
}

static PyObject *ChenLee_getStream(ChenLee *self)
{
    GET_STREAM
}

static PyObject *ChenLee_play(ChenLee *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *ChenLee_stop(ChenLee *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *ChenLee_setMul(ChenLee *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *ChenLee_setAdd(ChenLee *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *ChenLee_setDiv(ChenLee *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *ChenLee_setSub(ChenLee *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *ChenLee_multiply(ChenLee *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *ChenLee_add(ChenLee *self, PyObject *arg)
{
    ADD
}

static PyObject *ChenLee_sub(ChenLee *self, PyObject *arg)
{
    SUB
}

static PyObject *ChenLee_div(ChenLee *self, PyObject *arg)
{
    DIV
}

static PyObject *ChenLee_inplace_multiply(ChenLee *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *ChenLee_inplace_add(ChenLee *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *ChenLee_inplace_sub(ChenLee *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *ChenLee_inplace_div(ChenLee *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *ChenLee_get_mul(ChenLee *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int ChenLee_set_mul(ChenLee *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = ChenLee_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *ChenLee_get_add(ChenLee *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int ChenLee_set_add(ChenLee *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = ChenLee_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *ChenLee_out(ChenLee *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void ChenLee_apply_pitch(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_chen_lee_set_pitch(object, value, source));
}

static PyObject *ChenLee_setPitch(ChenLee *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->pitch, ChenLee_apply_pitch, &self->dsp, self->dsp.base.bufsize);
}

static void ChenLee_apply_chaos(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_chen_lee_set_chaos(object, value, source));
}

static PyObject *ChenLee_setChaos(ChenLee *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->chaos, ChenLee_apply_chaos, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *ChenLee_get_pitch(ChenLee *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->pitch, self->dsp.pitch);
}

static int ChenLee_set_pitch(ChenLee *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete pitch.");

        return -1;
    }

    PyObject *result = ChenLee_setPitch(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *ChenLee_get_chaos(ChenLee *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->chaos, self->dsp.chaos);
}

static int ChenLee_set_chaos(ChenLee *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete chaos.");

        return -1;
    }

    PyObject *result = ChenLee_setChaos(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *ChenLee_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *pitch = NULL;
    PyObject *chaos = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"pitch", "chaos", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "|OOOO",
        keywords,
        &pitch,
        &chaos,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    ChenLee *self = (ChenLee *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (oscillator_error(asig_chen_lee_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(ChenLee_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (pitch)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setPitch", pitch);
    }

    if (chaos)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setChaos", chaos);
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef ChenLee_getset[] = {
    {"pitch", (getter)ChenLee_get_pitch, (setter)ChenLee_set_pitch, NULL, NULL},
    {"chaos", (getter)ChenLee_get_chaos, (setter)ChenLee_set_chaos, NULL, NULL},
    {"mul", (getter)ChenLee_get_mul, (setter)ChenLee_set_mul, NULL, NULL},
    {"add", (getter)ChenLee_get_add, (setter)ChenLee_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef ChenLee_members[] = {
    {"server", T_OBJECT_EX, offsetof(ChenLee, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(ChenLee, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef ChenLee_methods[] = {
    {"getServer", (PyCFunction)ChenLee_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)ChenLee_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)ChenLee_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)ChenLee_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)ChenLee_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setPitch", (PyCFunction)ChenLee_setPitch, METH_O, "setPitch."},
    {"setChaos", (PyCFunction)ChenLee_setChaos, METH_O, "setChaos."},
    {"setMul", (PyCFunction)ChenLee_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)ChenLee_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)ChenLee_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)ChenLee_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot ChenLeeType_slots[] = {
    {Py_tp_dealloc, ChenLee_dealloc},
    {Py_tp_traverse, ChenLee_traverse},
    {Py_tp_clear, ChenLee_clear},
    {Py_tp_methods, ChenLee_methods},
    {Py_tp_members, ChenLee_members},
    {Py_tp_getset, ChenLee_getset},
    {Py_tp_new, ChenLee_new},
    {Py_nb_add, ChenLee_add},
    {Py_nb_subtract, ChenLee_sub},
    {Py_nb_multiply, ChenLee_multiply},
    {Py_nb_true_divide, ChenLee_div},
    {Py_nb_inplace_add, ChenLee_inplace_add},
    {Py_nb_inplace_subtract, ChenLee_inplace_sub},
    {Py_nb_inplace_multiply, ChenLee_inplace_multiply},
    {Py_nb_inplace_true_divide, ChenLee_inplace_div},
    {Py_tp_doc, "ChenLee native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec ChenLeeType_spec = {
    "_pyo.ChenLee_base", sizeof(ChenLee), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, ChenLeeType_slots
};

PyTypeObject *PyoCreateChenLeeType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ChenLeeType_spec, NULL);
}

/* Python owners and concrete native ChenLeeAlt state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_chen_lee_alt dsp;
} ChenLeeAlt;

static void ChenLeeAlt_compute(ChenLeeAlt *self)
{
    asig_chen_lee_alt_process(&self->dsp);
}

static int ChenLeeAlt_traverse(ChenLeeAlt *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->producer);

    return 0;
}

static int ChenLeeAlt_clear(ChenLeeAlt *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_chen_lee_alt_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->producer);
    Py_CLEAR(self->server);

    return 0;
}

static void ChenLeeAlt_dealloc(ChenLeeAlt *self)
{
    pyo_GC_UNTRACK(self);
    ChenLeeAlt_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *ChenLeeAlt_getServer(ChenLeeAlt *self)
{
    GET_SERVER
}

static PyObject *ChenLeeAlt_getStream(ChenLeeAlt *self)
{
    GET_STREAM
}

static PyObject *ChenLeeAlt_play(ChenLeeAlt *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 0);
}

static PyObject *ChenLeeAlt_stop(ChenLeeAlt *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.output.base, args, kwds);
}

static PyObject *ChenLeeAlt_setMul(ChenLeeAlt *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *ChenLeeAlt_setAdd(ChenLeeAlt *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *ChenLeeAlt_setDiv(ChenLeeAlt *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *ChenLeeAlt_setSub(ChenLeeAlt *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *ChenLeeAlt_multiply(ChenLeeAlt *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *ChenLeeAlt_add(ChenLeeAlt *self, PyObject *arg)
{
    ADD
}

static PyObject *ChenLeeAlt_sub(ChenLeeAlt *self, PyObject *arg)
{
    SUB
}

static PyObject *ChenLeeAlt_div(ChenLeeAlt *self, PyObject *arg)
{
    DIV
}

static PyObject *ChenLeeAlt_inplace_multiply(ChenLeeAlt *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *ChenLeeAlt_inplace_add(ChenLeeAlt *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *ChenLeeAlt_inplace_sub(ChenLeeAlt *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *ChenLeeAlt_inplace_div(ChenLeeAlt *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *ChenLeeAlt_get_mul(ChenLeeAlt *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.output.base.mul);
}

static int ChenLeeAlt_set_mul(ChenLeeAlt *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = ChenLeeAlt_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *ChenLeeAlt_get_add(ChenLeeAlt *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.output.base.add);
}

static int ChenLeeAlt_set_add(ChenLeeAlt *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = ChenLeeAlt_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *ChenLeeAlt_out(ChenLeeAlt *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 1);
}

static PyObject *ChenLeeAlt_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"mainChenLee", "mul", "alt", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OO",
        keywords,
        &producer,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    ChenLeeAlt *self = (ChenLeeAlt *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_CHENLEE)) ||
        ((ChenLee *)producer)->server != self->server)
    {
        PyErr_SetString(PyExc_TypeError, "Expected a matching ChenLee producer.");
        Py_DECREF(self);

        return NULL;
    }

    self->producer = Py_NewRef(producer);
    if (oscillator_error(asig_chen_lee_alt_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        &((ChenLee *)producer)->dsp,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(ChenLeeAlt_compute));
    Stream_bindCore(self->stream, &self->dsp.output.base.stream);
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef ChenLeeAlt_getset[] = {
    {"mul", (getter)ChenLeeAlt_get_mul, (setter)ChenLeeAlt_set_mul, NULL, NULL},
    {"add", (getter)ChenLeeAlt_get_add, (setter)ChenLeeAlt_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef ChenLeeAlt_members[] = {
    {"server", T_OBJECT_EX, offsetof(ChenLeeAlt, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(ChenLeeAlt, stream), READONLY, "Stream."},
    {"mainChenLee", T_OBJECT_EX, offsetof(ChenLeeAlt, producer), READONLY, "Producer."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef ChenLeeAlt_methods[] = {
    {"getServer", (PyCFunction)ChenLeeAlt_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)ChenLeeAlt_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)ChenLeeAlt_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)ChenLeeAlt_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)ChenLeeAlt_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setMul", (PyCFunction)ChenLeeAlt_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)ChenLeeAlt_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)ChenLeeAlt_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)ChenLeeAlt_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot ChenLeeAltType_slots[] = {
    {Py_tp_dealloc, ChenLeeAlt_dealloc},
    {Py_tp_traverse, ChenLeeAlt_traverse},
    {Py_tp_clear, ChenLeeAlt_clear},
    {Py_tp_methods, ChenLeeAlt_methods},
    {Py_tp_members, ChenLeeAlt_members},
    {Py_tp_getset, ChenLeeAlt_getset},
    {Py_tp_new, ChenLeeAlt_new},
    {Py_nb_add, ChenLeeAlt_add},
    {Py_nb_subtract, ChenLeeAlt_sub},
    {Py_nb_multiply, ChenLeeAlt_multiply},
    {Py_nb_true_divide, ChenLeeAlt_div},
    {Py_nb_inplace_add, ChenLeeAlt_inplace_add},
    {Py_nb_inplace_subtract, ChenLeeAlt_inplace_sub},
    {Py_nb_inplace_multiply, ChenLeeAlt_inplace_multiply},
    {Py_nb_inplace_true_divide, ChenLeeAlt_inplace_div},
    {Py_tp_doc, "ChenLeeAlt native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec ChenLeeAltType_spec = {
    "_pyo.ChenLeeAlt_base", sizeof(ChenLeeAlt), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, ChenLeeAltType_slots
};

PyTypeObject *PyoCreateChenLeeAltType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ChenLeeAltType_spec, NULL);
}

/* Python owners and concrete native SumOsc state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter freq;
    AsigParameter ratio;
    AsigParameter index;
    asig_sum_osc dsp;
} SumOsc;

static void SumOsc_compute(SumOsc *self)
{
    asig_sum_osc_process(&self->dsp);
}

static int SumOsc_traverse(SumOsc *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->ratio.object);
    Py_VISIT(self->ratio.stream);
    Py_VISIT(self->index.object);
    Py_VISIT(self->index.stream);

    return 0;
}

static int SumOsc_clear(SumOsc *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_sum_osc_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->ratio);
    Asig_ClearParameter(&self->index);
    Py_CLEAR(self->server);

    return 0;
}

static void SumOsc_dealloc(SumOsc *self)
{
    pyo_GC_UNTRACK(self);
    SumOsc_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *SumOsc_getServer(SumOsc *self)
{
    GET_SERVER
}

static PyObject *SumOsc_getStream(SumOsc *self)
{
    GET_STREAM
}

static PyObject *SumOsc_play(SumOsc *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *SumOsc_stop(SumOsc *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *SumOsc_setMul(SumOsc *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *SumOsc_setAdd(SumOsc *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SumOsc_setDiv(SumOsc *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *SumOsc_setSub(SumOsc *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SumOsc_multiply(SumOsc *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *SumOsc_add(SumOsc *self, PyObject *arg)
{
    ADD
}

static PyObject *SumOsc_sub(SumOsc *self, PyObject *arg)
{
    SUB
}

static PyObject *SumOsc_div(SumOsc *self, PyObject *arg)
{
    DIV
}

static PyObject *SumOsc_inplace_multiply(SumOsc *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *SumOsc_inplace_add(SumOsc *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *SumOsc_inplace_sub(SumOsc *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *SumOsc_inplace_div(SumOsc *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *SumOsc_get_mul(SumOsc *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int SumOsc_set_mul(SumOsc *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = SumOsc_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SumOsc_get_add(SumOsc *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int SumOsc_set_add(SumOsc *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = SumOsc_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SumOsc_out(SumOsc *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void SumOsc_apply_freq(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_sum_osc_set_freq(object, value, source));
}

static PyObject *SumOsc_setFreq(SumOsc *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, SumOsc_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static void SumOsc_apply_ratio(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_sum_osc_set_ratio(object, value, source));
}

static PyObject *SumOsc_setRatio(SumOsc *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->ratio, SumOsc_apply_ratio, &self->dsp, self->dsp.base.bufsize);
}

static void SumOsc_apply_index(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_sum_osc_set_index(object, value, source));
}

static PyObject *SumOsc_setIndex(SumOsc *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->index, SumOsc_apply_index, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *SumOsc_get_freq(SumOsc *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int SumOsc_set_freq(SumOsc *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = SumOsc_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SumOsc_get_ratio(SumOsc *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->ratio, self->dsp.ratio);
}

static int SumOsc_set_ratio(SumOsc *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete ratio.");

        return -1;
    }

    PyObject *result = SumOsc_setRatio(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SumOsc_get_index(SumOsc *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->index, self->dsp.index);
}

static int SumOsc_set_index(SumOsc *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete index.");

        return -1;
    }

    PyObject *result = SumOsc_setIndex(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SumOsc_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *freq = NULL;
    PyObject *ratio = NULL;
    PyObject *index = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"freq", "ratio", "index", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "|OOOOO",
        keywords,
        &freq,
        &ratio,
        &index,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    SumOsc *self = (SumOsc *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (oscillator_error(asig_sum_osc_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(SumOsc_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef SumOsc_getset[] = {
    {"freq", (getter)SumOsc_get_freq, (setter)SumOsc_set_freq, NULL, NULL},
    {"ratio", (getter)SumOsc_get_ratio, (setter)SumOsc_set_ratio, NULL, NULL},
    {"index", (getter)SumOsc_get_index, (setter)SumOsc_set_index, NULL, NULL},
    {"mul", (getter)SumOsc_get_mul, (setter)SumOsc_set_mul, NULL, NULL},
    {"add", (getter)SumOsc_get_add, (setter)SumOsc_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef SumOsc_members[] = {
    {"server", T_OBJECT_EX, offsetof(SumOsc, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(SumOsc, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef SumOsc_methods[] = {
    {"getServer", (PyCFunction)SumOsc_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)SumOsc_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)SumOsc_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)SumOsc_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)SumOsc_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setFreq", (PyCFunction)SumOsc_setFreq, METH_O, "setFreq."},
    {"setRatio", (PyCFunction)SumOsc_setRatio, METH_O, "setRatio."},
    {"setIndex", (PyCFunction)SumOsc_setIndex, METH_O, "setIndex."},
    {"setMul", (PyCFunction)SumOsc_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)SumOsc_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)SumOsc_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)SumOsc_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot SumOscType_slots[] = {
    {Py_tp_dealloc, SumOsc_dealloc},
    {Py_tp_traverse, SumOsc_traverse},
    {Py_tp_clear, SumOsc_clear},
    {Py_tp_methods, SumOsc_methods},
    {Py_tp_members, SumOsc_members},
    {Py_tp_getset, SumOsc_getset},
    {Py_tp_new, SumOsc_new},
    {Py_nb_add, SumOsc_add},
    {Py_nb_subtract, SumOsc_sub},
    {Py_nb_multiply, SumOsc_multiply},
    {Py_nb_true_divide, SumOsc_div},
    {Py_nb_inplace_add, SumOsc_inplace_add},
    {Py_nb_inplace_subtract, SumOsc_inplace_sub},
    {Py_nb_inplace_multiply, SumOsc_inplace_multiply},
    {Py_nb_inplace_true_divide, SumOsc_inplace_div},
    {Py_tp_doc, "SumOsc native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec SumOscType_spec = {
    "_pyo.SumOsc_base", sizeof(SumOsc), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, SumOscType_slots
};

PyTypeObject *PyoCreateSumOscType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SumOscType_spec, NULL);
}

/* Python owners and concrete native SuperSaw state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter freq;
    AsigParameter detune;
    AsigParameter bal;
    asig_super_saw dsp;
} SuperSaw;

static void SuperSaw_compute(SuperSaw *self)
{
    asig_super_saw_process(&self->dsp);
}

static int SuperSaw_traverse(SuperSaw *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->detune.object);
    Py_VISIT(self->detune.stream);
    Py_VISIT(self->bal.object);
    Py_VISIT(self->bal.stream);

    return 0;
}

static int SuperSaw_clear(SuperSaw *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_super_saw_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->detune);
    Asig_ClearParameter(&self->bal);
    Py_CLEAR(self->server);

    return 0;
}

static void SuperSaw_dealloc(SuperSaw *self)
{
    pyo_GC_UNTRACK(self);
    SuperSaw_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *SuperSaw_getServer(SuperSaw *self)
{
    GET_SERVER
}

static PyObject *SuperSaw_getStream(SuperSaw *self)
{
    GET_STREAM
}

static PyObject *SuperSaw_play(SuperSaw *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *SuperSaw_stop(SuperSaw *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *SuperSaw_setMul(SuperSaw *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *SuperSaw_setAdd(SuperSaw *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SuperSaw_setDiv(SuperSaw *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *SuperSaw_setSub(SuperSaw *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SuperSaw_multiply(SuperSaw *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *SuperSaw_add(SuperSaw *self, PyObject *arg)
{
    ADD
}

static PyObject *SuperSaw_sub(SuperSaw *self, PyObject *arg)
{
    SUB
}

static PyObject *SuperSaw_div(SuperSaw *self, PyObject *arg)
{
    DIV
}

static PyObject *SuperSaw_inplace_multiply(SuperSaw *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *SuperSaw_inplace_add(SuperSaw *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *SuperSaw_inplace_sub(SuperSaw *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *SuperSaw_inplace_div(SuperSaw *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *SuperSaw_get_mul(SuperSaw *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int SuperSaw_set_mul(SuperSaw *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = SuperSaw_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SuperSaw_get_add(SuperSaw *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int SuperSaw_set_add(SuperSaw *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = SuperSaw_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SuperSaw_out(SuperSaw *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void SuperSaw_apply_freq(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_super_saw_set_freq(object, value, source));
}

static PyObject *SuperSaw_setFreq(SuperSaw *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, SuperSaw_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static void SuperSaw_apply_detune(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_super_saw_set_detune(object, value, source));
}

static PyObject *SuperSaw_setDetune(SuperSaw *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->detune, SuperSaw_apply_detune, &self->dsp, self->dsp.base.bufsize);
}

static void SuperSaw_apply_bal(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_super_saw_set_bal(object, value, source));
}

static PyObject *SuperSaw_setBal(SuperSaw *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->bal, SuperSaw_apply_bal, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *SuperSaw_get_freq(SuperSaw *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int SuperSaw_set_freq(SuperSaw *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = SuperSaw_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SuperSaw_get_detune(SuperSaw *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->detune, self->dsp.detune);
}

static int SuperSaw_set_detune(SuperSaw *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete detune.");

        return -1;
    }

    PyObject *result = SuperSaw_setDetune(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SuperSaw_get_bal(SuperSaw *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->bal, self->dsp.bal);
}

static int SuperSaw_set_bal(SuperSaw *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete bal.");

        return -1;
    }

    PyObject *result = SuperSaw_setBal(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SuperSaw_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *freq = NULL;
    PyObject *detune = NULL;
    PyObject *bal = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"freq", "detune", "bal", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "|OOOOO",
        keywords,
        &freq,
        &detune,
        &bal,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    SuperSaw *self = (SuperSaw *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (oscillator_error(asig_super_saw_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(SuperSaw_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq", freq);
    }

    if (detune)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDetune", detune);
    }

    if (bal)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setBal", bal);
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef SuperSaw_getset[] = {
    {"freq", (getter)SuperSaw_get_freq, (setter)SuperSaw_set_freq, NULL, NULL},
    {"detune", (getter)SuperSaw_get_detune, (setter)SuperSaw_set_detune, NULL, NULL},
    {"bal", (getter)SuperSaw_get_bal, (setter)SuperSaw_set_bal, NULL, NULL},
    {"mul", (getter)SuperSaw_get_mul, (setter)SuperSaw_set_mul, NULL, NULL},
    {"add", (getter)SuperSaw_get_add, (setter)SuperSaw_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef SuperSaw_members[] = {
    {"server", T_OBJECT_EX, offsetof(SuperSaw, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(SuperSaw, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef SuperSaw_methods[] = {
    {"getServer", (PyCFunction)SuperSaw_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)SuperSaw_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)SuperSaw_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)SuperSaw_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)SuperSaw_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setFreq", (PyCFunction)SuperSaw_setFreq, METH_O, "setFreq."},
    {"setDetune", (PyCFunction)SuperSaw_setDetune, METH_O, "setDetune."},
    {"setBal", (PyCFunction)SuperSaw_setBal, METH_O, "setBal."},
    {"setMul", (PyCFunction)SuperSaw_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)SuperSaw_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)SuperSaw_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)SuperSaw_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot SuperSawType_slots[] = {
    {Py_tp_dealloc, SuperSaw_dealloc},
    {Py_tp_traverse, SuperSaw_traverse},
    {Py_tp_clear, SuperSaw_clear},
    {Py_tp_methods, SuperSaw_methods},
    {Py_tp_members, SuperSaw_members},
    {Py_tp_getset, SuperSaw_getset},
    {Py_tp_new, SuperSaw_new},
    {Py_nb_add, SuperSaw_add},
    {Py_nb_subtract, SuperSaw_sub},
    {Py_nb_multiply, SuperSaw_multiply},
    {Py_nb_true_divide, SuperSaw_div},
    {Py_nb_inplace_add, SuperSaw_inplace_add},
    {Py_nb_inplace_subtract, SuperSaw_inplace_sub},
    {Py_nb_inplace_multiply, SuperSaw_inplace_multiply},
    {Py_nb_inplace_true_divide, SuperSaw_inplace_div},
    {Py_tp_doc, "SuperSaw native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec SuperSawType_spec = {
    "_pyo.SuperSaw_base", sizeof(SuperSaw), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, SuperSawType_slots
};

PyTypeObject *PyoCreateSuperSawType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SuperSawType_spec, NULL);
}

/* Python owners and concrete native RCOsc state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter freq;
    AsigParameter sharp;
    asig_rc_osc dsp;
} RCOsc;

static void RCOsc_compute(RCOsc *self)
{
    asig_rc_osc_process(&self->dsp);
}

static int RCOsc_traverse(RCOsc *self, visitproc visit, void *arg)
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

static int RCOsc_clear(RCOsc *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_rc_osc_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->sharp);
    Py_CLEAR(self->server);

    return 0;
}

static void RCOsc_dealloc(RCOsc *self)
{
    pyo_GC_UNTRACK(self);
    RCOsc_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *RCOsc_getServer(RCOsc *self)
{
    GET_SERVER
}

static PyObject *RCOsc_getStream(RCOsc *self)
{
    GET_STREAM
}

static PyObject *RCOsc_play(RCOsc *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *RCOsc_stop(RCOsc *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *RCOsc_setMul(RCOsc *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *RCOsc_setAdd(RCOsc *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *RCOsc_setDiv(RCOsc *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *RCOsc_setSub(RCOsc *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *RCOsc_multiply(RCOsc *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *RCOsc_add(RCOsc *self, PyObject *arg)
{
    ADD
}

static PyObject *RCOsc_sub(RCOsc *self, PyObject *arg)
{
    SUB
}

static PyObject *RCOsc_div(RCOsc *self, PyObject *arg)
{
    DIV
}

static PyObject *RCOsc_inplace_multiply(RCOsc *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *RCOsc_inplace_add(RCOsc *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *RCOsc_inplace_sub(RCOsc *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *RCOsc_inplace_div(RCOsc *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *RCOsc_get_mul(RCOsc *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int RCOsc_set_mul(RCOsc *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = RCOsc_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *RCOsc_get_add(RCOsc *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int RCOsc_set_add(RCOsc *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = RCOsc_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *RCOsc_out(RCOsc *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void RCOsc_apply_freq(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_rc_osc_set_freq(object, value, source));
}

static PyObject *RCOsc_setFreq(RCOsc *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq, RCOsc_apply_freq, &self->dsp, self->dsp.base.bufsize);
}

static void RCOsc_apply_sharp(void *object, double value, const asig_stream *source)
{
    oscillator_error(asig_rc_osc_set_sharp(object, value, source));
}

static PyObject *RCOsc_setSharp(RCOsc *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->sharp, RCOsc_apply_sharp, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *RCOsc_get_freq(RCOsc *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->freq, self->dsp.freq);
}

static int RCOsc_set_freq(RCOsc *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq.");

        return -1;
    }

    PyObject *result = RCOsc_setFreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *RCOsc_get_sharp(RCOsc *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->sharp, self->dsp.sharp);
}

static int RCOsc_set_sharp(RCOsc *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete sharp.");

        return -1;
    }

    PyObject *result = RCOsc_setSharp(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *RCOsc_reset(RCOsc *self)
{
    asig_rc_osc_reset(&self->dsp);

    Py_RETURN_NONE;
}

static PyObject *RCOsc_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *freq = NULL;
    PyObject *sharp = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"freq", "sharp", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "|OOOO",
        keywords,
        &freq,
        &sharp,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    RCOsc *self = (RCOsc *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (oscillator_error(asig_rc_osc_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(RCOsc_compute));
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

    return (PyObject *)self;
}

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef RCOsc_getset[] = {
    {"freq", (getter)RCOsc_get_freq, (setter)RCOsc_set_freq, NULL, NULL},
    {"sharp", (getter)RCOsc_get_sharp, (setter)RCOsc_set_sharp, NULL, NULL},
    {"mul", (getter)RCOsc_get_mul, (setter)RCOsc_set_mul, NULL, NULL},
    {"add", (getter)RCOsc_get_add, (setter)RCOsc_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef RCOsc_members[] = {
    {"server", T_OBJECT_EX, offsetof(RCOsc, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(RCOsc, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef RCOsc_methods[] = {
    {"getServer", (PyCFunction)RCOsc_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)RCOsc_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)RCOsc_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)RCOsc_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)RCOsc_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setFreq", (PyCFunction)RCOsc_setFreq, METH_O, "setFreq."},
    {"setSharp", (PyCFunction)RCOsc_setSharp, METH_O, "setSharp."},
    {"reset", (PyCFunction)RCOsc_reset, METH_NOARGS, "reset."},
    {"setMul", (PyCFunction)RCOsc_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)RCOsc_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)RCOsc_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)RCOsc_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot RCOscType_slots[] = {
    {Py_tp_dealloc, RCOsc_dealloc},
    {Py_tp_traverse, RCOsc_traverse},
    {Py_tp_clear, RCOsc_clear},
    {Py_tp_methods, RCOsc_methods},
    {Py_tp_members, RCOsc_members},
    {Py_tp_getset, RCOsc_getset},
    {Py_tp_new, RCOsc_new},
    {Py_nb_add, RCOsc_add},
    {Py_nb_subtract, RCOsc_sub},
    {Py_nb_multiply, RCOsc_multiply},
    {Py_nb_true_divide, RCOsc_div},
    {Py_nb_inplace_add, RCOsc_inplace_add},
    {Py_nb_inplace_subtract, RCOsc_inplace_sub},
    {Py_nb_inplace_multiply, RCOsc_inplace_multiply},
    {Py_nb_inplace_true_divide, RCOsc_inplace_div},
    {Py_tp_doc, "RCOsc native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec RCOscType_spec = {
    "_pyo.RCOsc_base", sizeof(RCOsc), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, RCOscType_slots
};

PyTypeObject *PyoCreateRCOscType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &RCOscType_spec, NULL);
}

/* Python owners and concrete native TableScale state. */
typedef struct
{
    asig_audio_HEAD
    TableStream *table;
    TableStream *outtable;
    asig_table_scale dsp;
} TableScale;

static void TableScale_compute(TableScale *self)
{
    asig_table_scale_process(&self->dsp);
}

static int TableScale_traverse(TableScale *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->table);
    Py_VISIT(self->outtable);

    return 0;
}

static int TableScale_clear(TableScale *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_table_scale_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->table);
    Py_CLEAR(self->outtable);
    Py_CLEAR(self->server);

    return 0;
}

static void TableScale_dealloc(TableScale *self)
{
    pyo_GC_UNTRACK(self);
    TableScale_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *TableScale_getServer(TableScale *self)
{
    GET_SERVER
}

static PyObject *TableScale_getStream(TableScale *self)
{
    GET_STREAM
}

static PyObject *TableScale_play(TableScale *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *TableScale_stop(TableScale *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *TableScale_setMul(TableScale *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *TableScale_setAdd(TableScale *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *TableScale_setDiv(TableScale *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *TableScale_setSub(TableScale *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *TableScale_multiply(TableScale *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *TableScale_add(TableScale *self, PyObject *arg)
{
    ADD
}

static PyObject *TableScale_sub(TableScale *self, PyObject *arg)
{
    SUB
}

static PyObject *TableScale_div(TableScale *self, PyObject *arg)
{
    DIV
}

static PyObject *TableScale_inplace_multiply(TableScale *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *TableScale_inplace_add(TableScale *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *TableScale_inplace_sub(TableScale *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *TableScale_inplace_div(TableScale *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *TableScale_get_mul(TableScale *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int TableScale_set_mul(TableScale *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TableScale_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TableScale_get_add(TableScale *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int TableScale_set_add(TableScale *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TableScale_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TableScale_out(TableScale *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *TableScale_getTable(TableScale *self)
{
    return Py_NewRef(self->table);
}

static PyObject *TableScale_setTable(TableScale *self, PyObject *arg)
{
    TableStream *next = Asig_GetTable(arg);
    if (!next)
    {
        return NULL;
    }

    if (oscillator_error(asig_table_scale_set_table(&self->dsp, next->core)) < 0)
    {
        Py_DECREF(next);

        return NULL;
    }

    Py_XSETREF(self->table, next);

    Py_RETURN_NONE;
}

static PyObject *TableScale_getOuttable(TableScale *self)
{
    return Py_NewRef(self->outtable);
}

static PyObject *TableScale_setOuttable(TableScale *self, PyObject *arg)
{
    TableStream *next = Asig_GetTable(arg);
    if (!next)
    {
        return NULL;
    }

    if (oscillator_error(asig_table_scale_set_outtable(&self->dsp, next->core)) < 0)
    {
        Py_DECREF(next);

        return NULL;
    }

    Py_XSETREF(self->outtable, next);

    Py_RETURN_NONE;
}

static PyObject *TableScale_get_table(TableScale *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->table);
}

static int TableScale_set_table(TableScale *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete table.");

        return -1;
    }

    PyObject *result = TableScale_setTable(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TableScale_get_outtable(TableScale *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->outtable);
}

static int TableScale_set_outtable(TableScale *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete outtable.");

        return -1;
    }

    PyObject *result = TableScale_setOuttable(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TableScale_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *table = NULL;
    PyObject *outtable = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"table", "outtable", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO|OO",
        keywords,
        &table,
        &outtable,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    TableScale *self = (TableScale *)type->tp_alloc(type, 0);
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

    self->outtable = Asig_GetTable(outtable);
    if (!self->outtable)
    {
        Py_DECREF(self);

        return NULL;
    }

    if (oscillator_error(asig_table_scale_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->table->core,
        self->outtable->core,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TableScale_compute));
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef TableScale_getset[] = {
    {"table", (getter)TableScale_get_table, (setter)TableScale_set_table, NULL, NULL},
    {"outtable", (getter)TableScale_get_outtable, (setter)TableScale_set_outtable, NULL, NULL},
    {"mul", (getter)TableScale_get_mul, (setter)TableScale_set_mul, NULL, NULL},
    {"add", (getter)TableScale_get_add, (setter)TableScale_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef TableScale_members[] = {
    {"server", T_OBJECT_EX, offsetof(TableScale, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(TableScale, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef TableScale_methods[] = {
    {"getTable", (PyCFunction)TableScale_getTable, METH_NOARGS, "getTable."},
    {"getOuttable", (PyCFunction)TableScale_getOuttable, METH_NOARGS, "getOuttable."},
    {"getServer", (PyCFunction)TableScale_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)TableScale_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)TableScale_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)TableScale_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)TableScale_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setTable", (PyCFunction)TableScale_setTable, METH_O, "setTable."},
    {"setOuttable", (PyCFunction)TableScale_setOuttable, METH_O, "setOuttable."},
    {"setMul", (PyCFunction)TableScale_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)TableScale_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)TableScale_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)TableScale_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot TableScaleType_slots[] = {
    {Py_tp_dealloc, TableScale_dealloc},
    {Py_tp_traverse, TableScale_traverse},
    {Py_tp_clear, TableScale_clear},
    {Py_tp_methods, TableScale_methods},
    {Py_tp_members, TableScale_members},
    {Py_tp_getset, TableScale_getset},
    {Py_tp_new, TableScale_new},
    {Py_nb_add, TableScale_add},
    {Py_nb_subtract, TableScale_sub},
    {Py_nb_multiply, TableScale_multiply},
    {Py_nb_true_divide, TableScale_div},
    {Py_nb_inplace_add, TableScale_inplace_add},
    {Py_nb_inplace_subtract, TableScale_inplace_sub},
    {Py_nb_inplace_multiply, TableScale_inplace_multiply},
    {Py_nb_inplace_true_divide, TableScale_inplace_div},
    {Py_tp_doc, "TableScale native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec TableScaleType_spec = {
    "_pyo.TableScale_base", sizeof(TableScale), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, TableScaleType_slots
};

PyTypeObject *PyoCreateTableScaleType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TableScaleType_spec, NULL);
}

/* Python owners and concrete native TableFill state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    TableStream *table;
    asig_table_fill dsp;
} TableFill;

static void TableFill_compute(TableFill *self)
{
    asig_table_fill_process(&self->dsp);
}

static int TableFill_traverse(TableFill *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->table);

    return 0;
}

static int TableFill_clear(TableFill *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_table_fill_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Py_CLEAR(self->table);
    Py_CLEAR(self->server);

    return 0;
}

static void TableFill_dealloc(TableFill *self)
{
    pyo_GC_UNTRACK(self);
    TableFill_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *TableFill_getServer(TableFill *self)
{
    GET_SERVER
}

static PyObject *TableFill_getStream(TableFill *self)
{
    GET_STREAM
}

static PyObject *TableFill_play(TableFill *self, PyObject *args, PyObject *kwds)
{
    asig_table_fill_reset(&self->dsp);

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *TableFill_stop(TableFill *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *TableFill_setInput(TableFill *self, PyObject *arg)
{
    Stream *stream = Asig_GetStream(arg, self->dsp.base.bufsize);
    if (!stream)
    {
        return NULL;
    }

    if (oscillator_error(asig_table_fill_set_input(&self->dsp, stream->core)) < 0)
    {
        Py_DECREF(stream);

        return NULL;
    }

    AsigParameter next = {Py_NewRef(arg), stream};
    Asig_ClearParameter(&self->input);
    self->input = next;

    Py_RETURN_NONE;
}

static PyObject *TableFill_getTable(TableFill *self)
{
    return Py_NewRef(self->table);
}

static PyObject *TableFill_setTable(TableFill *self, PyObject *arg)
{
    TableStream *next = Asig_GetTable(arg);
    if (!next)
    {
        return NULL;
    }

    if (oscillator_error(asig_table_fill_set_table(&self->dsp, next->core)) < 0)
    {
        Py_DECREF(next);

        return NULL;
    }

    Py_XSETREF(self->table, next);

    Py_RETURN_NONE;
}

static PyObject *TableFill_get_input(TableFill *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input.object);
}

static int TableFill_set_input(TableFill *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    PyObject *result = TableFill_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TableFill_get_table(TableFill *self, void *closure)
{
    (void)closure;

    return TableFill_getTable(self);
}

static int TableFill_set_table(TableFill *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete table.");

        return -1;
    }

    PyObject *result = TableFill_setTable(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TableFill_getCurrentPos(TableFill *self)
{
    return PyLong_FromSsize_t(self->dsp.pointer);
}

static PyObject *TableFill_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input = NULL;
    PyObject *table = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"input", "table", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO",
        keywords,
        &input,
        &table
    ))
    {
        return NULL;
    }

    TableFill *self = (TableFill *)type->tp_alloc(type, 0);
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

    self->input.stream = Asig_GetStream(input, asig_server_get_buffer_size(&((Server *)self->server)->dsp));
    if (!self->input.stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input.object = Py_NewRef(input);
    if (oscillator_error(asig_table_fill_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->table->core,
        self->input.stream->core,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TableFill_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef TableFill_getset[] = {
    {"input", (getter)TableFill_get_input, (setter)TableFill_set_input, NULL, NULL},
    {"table", (getter)TableFill_get_table, (setter)TableFill_set_table, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef TableFill_members[] = {
    {"server", T_OBJECT_EX, offsetof(TableFill, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(TableFill, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef TableFill_methods[] = {
    {"getServer", (PyCFunction)TableFill_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)TableFill_getStream, METH_NOARGS, "_getStream."},
    {"setTable", (PyCFunction)TableFill_setTable, METH_O, "setTable."},
    {"play", (PyCFunction)TableFill_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)TableFill_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"getCurrentPos", (PyCFunction)TableFill_getCurrentPos, METH_NOARGS, "getCurrentPos."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot TableFillType_slots[] = {
    {Py_tp_dealloc, TableFill_dealloc},
    {Py_tp_traverse, TableFill_traverse},
    {Py_tp_clear, TableFill_clear},
    {Py_tp_methods, TableFill_methods},
    {Py_tp_members, TableFill_members},
    {Py_tp_getset, TableFill_getset},
    {Py_tp_new, TableFill_new},
    {Py_tp_doc, "TableFill native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec TableFillType_spec = {
    "_pyo.TableFill_base", sizeof(TableFill), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, TableFillType_slots
};

PyTypeObject *PyoCreateTableFillType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TableFillType_spec, NULL);
}

/* Python owners and concrete native TableScan state. */
typedef struct
{
    asig_audio_HEAD
    TableStream *table;
    asig_table_scan dsp;
} TableScan;

static void TableScan_compute(TableScan *self)
{
    asig_table_scan_process(&self->dsp);
}

static int TableScan_traverse(TableScan *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->table);

    return 0;
}

static int TableScan_clear(TableScan *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_table_scan_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->table);
    Py_CLEAR(self->server);

    return 0;
}

static void TableScan_dealloc(TableScan *self)
{
    pyo_GC_UNTRACK(self);
    TableScan_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *TableScan_getServer(TableScan *self)
{
    GET_SERVER
}

static PyObject *TableScan_getStream(TableScan *self)
{
    GET_STREAM
}

static PyObject *TableScan_play(TableScan *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *TableScan_stop(TableScan *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *TableScan_setMul(TableScan *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *TableScan_setAdd(TableScan *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *TableScan_setDiv(TableScan *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *TableScan_setSub(TableScan *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *TableScan_multiply(TableScan *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *TableScan_add(TableScan *self, PyObject *arg)
{
    ADD
}

static PyObject *TableScan_sub(TableScan *self, PyObject *arg)
{
    SUB
}

static PyObject *TableScan_div(TableScan *self, PyObject *arg)
{
    DIV
}

static PyObject *TableScan_inplace_multiply(TableScan *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *TableScan_inplace_add(TableScan *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *TableScan_inplace_sub(TableScan *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *TableScan_inplace_div(TableScan *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *TableScan_get_mul(TableScan *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int TableScan_set_mul(TableScan *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TableScan_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TableScan_get_add(TableScan *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int TableScan_set_add(TableScan *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TableScan_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TableScan_out(TableScan *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *TableScan_getTable(TableScan *self)
{
    return Py_NewRef(self->table);
}

static PyObject *TableScan_setTable(TableScan *self, PyObject *arg)
{
    TableStream *next = Asig_GetTable(arg);
    if (!next)
    {
        return NULL;
    }

    if (oscillator_error(asig_table_scan_set_table(&self->dsp, next->core)) < 0)
    {
        Py_DECREF(next);

        return NULL;
    }

    Py_XSETREF(self->table, next);

    Py_RETURN_NONE;
}

static PyObject *TableScan_get_table(TableScan *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->table);
}

static int TableScan_set_table(TableScan *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete table.");

        return -1;
    }

    PyObject *result = TableScan_setTable(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TableScan_reset(TableScan *self)
{
    asig_table_scan_reset(&self->dsp);

    Py_RETURN_NONE;
}

static PyObject *TableScan_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *table = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing positional and keyword constructor order. */
    static char *keywords[] = {"table", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OO",
        keywords,
        &table,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    TableScan *self = (TableScan *)type->tp_alloc(type, 0);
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

    if (oscillator_error(asig_table_scan_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->table->core,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TableScan_compute));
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

/* Native-backed settings and checked retained-provider properties. */
static PyGetSetDef TableScan_getset[] = {
    {"table", (getter)TableScan_get_table, (setter)TableScan_set_table, NULL, NULL},
    {"mul", (getter)TableScan_get_mul, (setter)TableScan_set_mul, NULL, NULL},
    {"add", (getter)TableScan_get_add, (setter)TableScan_set_add, NULL, NULL},
    {NULL}
};

/* Immutable binding identities and producer owners. */
static PyMemberDef TableScan_members[] = {
    {"server", T_OBJECT_EX, offsetof(TableScan, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(TableScan, stream), READONLY, "Stream."},
    {NULL}
};

/* Retained public method inventory. */
static PyMethodDef TableScan_methods[] = {
    {"getTable", (PyCFunction)TableScan_getTable, METH_NOARGS, "getTable."},
    {"getServer", (PyCFunction)TableScan_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)TableScan_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)TableScan_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"out", (PyCFunction)TableScan_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"stop", (PyCFunction)TableScan_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setTable", (PyCFunction)TableScan_setTable, METH_O, "setTable."},
    {"reset", (PyCFunction)TableScan_reset, METH_NOARGS, "reset."},
    {"setMul", (PyCFunction)TableScan_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)TableScan_setAdd, METH_O, "setAdd."},
    {"setSub", (PyCFunction)TableScan_setSub, METH_O, "setSub."},
    {"setDiv", (PyCFunction)TableScan_setDiv, METH_O, "setDiv."},
    {NULL}
};

/* Heap type lifecycle and arithmetic slots. */
static PyType_Slot TableScanType_slots[] = {
    {Py_tp_dealloc, TableScan_dealloc},
    {Py_tp_traverse, TableScan_traverse},
    {Py_tp_clear, TableScan_clear},
    {Py_tp_methods, TableScan_methods},
    {Py_tp_members, TableScan_members},
    {Py_tp_getset, TableScan_getset},
    {Py_tp_new, TableScan_new},
    {Py_nb_add, TableScan_add},
    {Py_nb_subtract, TableScan_sub},
    {Py_nb_multiply, TableScan_multiply},
    {Py_nb_true_divide, TableScan_div},
    {Py_nb_inplace_add, TableScan_inplace_add},
    {Py_nb_inplace_subtract, TableScan_inplace_sub},
    {Py_nb_inplace_multiply, TableScan_inplace_multiply},
    {Py_nb_inplace_true_divide, TableScan_inplace_div},
    {Py_tp_doc, "TableScan native-backed processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec TableScanType_spec = {
    "_pyo.TableScan_base", sizeof(TableScan), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, TableScanType_slots
};

PyTypeObject *PyoCreateTableScanType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TableScanType_spec, NULL);
}
