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
#include "asigmodule.h"

#include <string.h>

static int dummy_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError,"Invalid signal configuration, duration or stream connection.");
    }

    return -1;
}

static void Dummy_compute(Dummy *self)
{
    asig_sig_process(&self->dsp);
}

static int Dummy_traverse(Dummy *self, visitproc visit, void *arg)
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

static int Dummy_clear(Dummy *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_sig_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Dummy_dealloc(Dummy *self)
{
    pyo_GC_UNTRACK(self);
    Dummy_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * Dummy_getServer(Dummy *self)
{
    GET_SERVER
}

static PyObject * Dummy_getStream(Dummy *self)
{
    GET_STREAM
}

static PyObject * Dummy_play(Dummy *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * Dummy_out(Dummy *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * Dummy_stop(Dummy *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * Dummy_setMul(Dummy *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * Dummy_setAdd(Dummy *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Dummy_setSub(Dummy *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Dummy_setDiv(Dummy *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * Dummy_multiply(Dummy *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * Dummy_add(Dummy *self, PyObject *arg)
{
    ADD
}

static PyObject * Dummy_sub(Dummy *self, PyObject *arg)
{
    SUB
}

static PyObject * Dummy_div(Dummy *self, PyObject *arg)
{
    DIV
}

static PyObject * Dummy_inplace_multiply(Dummy *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * Dummy_inplace_add(Dummy *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * Dummy_inplace_sub(Dummy *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * Dummy_inplace_div(Dummy *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * Dummy_get_mul(Dummy *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Dummy_set_mul(Dummy *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Dummy_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Dummy_get_add(Dummy *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Dummy_set_add(Dummy *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Dummy_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native input setter; reference conversion commits before old providers are released. */
static void Dummy_apply_input(void *object, double value, const asig_stream *source)
{
    dummy_error(asig_sig_set_value(object, value, source));
}

static PyObject * Dummy_setInput(Dummy *self, PyObject *arg)
{
    PyObject *result = Asig_SetParameter(arg, &self->input, Dummy_apply_input, &self->dsp, self->dsp.base.bufsize);
    if (result)
    {
        /* Arithmetic expressions expose an eagerly computed initial block. */
        asig_sig_process(&self->dsp);
    }

    return result;
}

static PyObject * Dummy_get_input(Dummy *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, self->dsp.value);
}

static int Dummy_set_input(Dummy *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete Dummy input.");
        return -1;
    }

    PyObject *result = Dummy_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

PyObject * Dummy_initialize(Dummy *self)
{
    if (self->dsp.base.data)
    {
        Py_RETURN_NONE;
    }

    if (Asig_InitBinding((PyObject *)self, &self->server, &self->stream) < 0)
    {
        return NULL;
    }

    if (dummy_error(asig_sig_init_from_server(&self->dsp, &((Server *)self->server)->dsp, NULL)) < 0)
    {
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Dummy_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PyObject *registered = PyObject_CallMethod(self->server, "addStream", "O", self->stream);
    if (!registered)
    {
        return NULL;
    }

    Py_DECREF(registered);
    asig_stream_start(&self->dsp.base.stream, 0, 0, 0, 0);
    Py_RETURN_NONE;
}

static PyObject * Dummy_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    /* Dummy construction has no public signal/control arguments. */
    static char *keywords[] = {NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "", keywords))
    {
        return NULL;
    }

    Dummy *self = (Dummy *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    PyObject *result = Dummy_initialize(self);
    if (!result)
    {
        Py_DECREF(self);
        return NULL;
    }

    Py_DECREF(result);

    return (PyObject *)self;
}

/* Preserve the extra expression reference released by ArithmeticDummy's facade. */
static PyObject * Dummy_decref(Dummy *self)
{
    Py_DECREF(self);
    Py_RETURN_NONE;
}

/* Checked native-backed arithmetic and input properties. */
static PyGetSetDef Dummy_getset[] =
{
    {"input", (getter)Dummy_get_input, (setter)Dummy_set_input, NULL, NULL},
    {"mul", (getter)Dummy_get_mul, (setter)Dummy_set_mul, NULL, NULL},
    {"add", (getter)Dummy_get_add, (setter)Dummy_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for Dummy_members. */
static PyMemberDef Dummy_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Dummy, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Dummy, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for Dummy_methods. */
static PyMethodDef Dummy_methods[] =
{
    {"getServer", (PyCFunction)Dummy_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Dummy_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Dummy_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Dummy_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Dummy_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setInput", (PyCFunction)Dummy_setInput, METH_O, "Sets the input sound object."},
    {"setMul", (PyCFunction)Dummy_setMul, METH_O, "Sets mul factor."},
    {"setAdd", (PyCFunction)Dummy_setAdd, METH_O, "Sets add factor."},
    {"setSub", (PyCFunction)Dummy_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Dummy_setDiv, METH_O, "Sets inverse mul factor."},
    {"decref", (PyCFunction)Dummy_decref, METH_NOARGS, "Decref self reference count."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for DummyType_slots. */
static PyType_Slot DummyType_slots[] =
{
    {Py_tp_dealloc, Dummy_dealloc},
    {Py_tp_doc, "Dummy objects."},
    {Py_tp_traverse, Dummy_traverse},
    {Py_tp_clear, Dummy_clear},
    {Py_tp_methods, Dummy_methods},
    {Py_tp_members, Dummy_members},
    {Py_tp_getset, Dummy_getset},
    {Py_nb_add, Dummy_add},
    {Py_nb_subtract, Dummy_sub},
    {Py_nb_multiply, Dummy_multiply},
    {Py_nb_true_divide, Dummy_div},
    {Py_nb_inplace_add, Dummy_inplace_add},
    {Py_nb_inplace_subtract, Dummy_inplace_sub},
    {Py_nb_inplace_multiply, Dummy_inplace_multiply},
    {Py_nb_inplace_true_divide, Dummy_inplace_div},
    {Py_tp_new, Dummy_new},
    {0, NULL}
};

/* Python type metadata for DummyType_spec. */
static PyType_Spec DummyType_spec =
{
    "_pyo.Dummy_base",
    sizeof(Dummy),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    DummyType_slots
};

PyTypeObject * PyoCreateDummyType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &DummyType_spec, NULL);
}
/************************************************************************************************/
/* TriggerDummy streamer */
/************************************************************************************************/
/* Python references and concrete native TriggerDummy state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    TriggerStream *input_stream;
    Stream *provider_stream;
    asig_stream source;
    asig_output dsp;
} TriggerDummy;

static void TriggerDummy_compute_next_data_frame(TriggerDummy *self)
{
    self->source.data = TriggerStream_getData(self->input_stream);
    if (self->source.data)
    {
        asig_output_process(&self->dsp);
    }
    else
    {
        memset(self->dsp.base.data, 0, (size_t)self->dsp.base.bufsize * sizeof(asig_sample));
    }
}

static int TriggerDummy_traverse(TriggerDummy *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->provider_stream);
    return 0;
}

static int TriggerDummy_clear(TriggerDummy *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_output_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->provider_stream);
    Py_CLEAR(self->server);
    return 0;
}

static void TriggerDummy_dealloc(TriggerDummy *self)
{
    pyo_GC_UNTRACK(self);
    TriggerDummy_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *TriggerDummy_getServer(TriggerDummy *self)
{
    Py_INCREF(self->server);
    return self->server;
}

static PyObject *TriggerDummy_getStream(TriggerDummy *self)
{
    Py_INCREF(self->stream);
    return (PyObject *)self->stream;
}

static PyObject *TriggerDummy_play(TriggerDummy *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *TriggerDummy_stop(TriggerDummy *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Stop(&self->dsp.base, args, kwds);
    return result;
}

static PyObject *TriggerDummy_setMul(TriggerDummy *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *TriggerDummy_setAdd(TriggerDummy *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *TriggerDummy_setSub(TriggerDummy *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *TriggerDummy_setDiv(TriggerDummy *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *TriggerDummy_multiply(TriggerDummy *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *TriggerDummy_add(TriggerDummy *self, PyObject *arg)
{
    ADD
}

static PyObject *TriggerDummy_sub(TriggerDummy *self, PyObject *arg)
{
    SUB
}

static PyObject *TriggerDummy_div(TriggerDummy *self, PyObject *arg)
{
    DIV
}

static PyObject *TriggerDummy_inplace_multiply(TriggerDummy *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *TriggerDummy_inplace_add(TriggerDummy *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *TriggerDummy_inplace_sub(TriggerDummy *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *TriggerDummy_inplace_div(TriggerDummy *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *TriggerDummy_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    static char *keywords[] = {"input", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O", keywords, &input))
    {
        return NULL;
    }

    TriggerDummy *self = (TriggerDummy *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    PyObject *schedule = PyObject_CallMethod(input, "_getStream", NULL);
    if (!schedule)
    {
        Py_DECREF(self);
        return NULL;
    }

    PyObject *raw = PyObject_CallMethod(input, "_getTriggerStream", NULL);
    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    if (!schedule || !raw ||
        !PyObject_TypeCheck(schedule, PyoType_GetCurrent(PYO_RUNTIME_TYPE_STREAM)) ||
        !PyObject_TypeCheck(raw, PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM)))
    {
        Py_XDECREF(schedule);
        Py_XDECREF(raw);
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_TypeError, "Expected a trigger provider with a scheduling stream.");
        }

        Py_DECREF(self);
        return NULL;
    }

    self->provider_stream = (Stream *)schedule;
    self->input_stream = (TriggerStream *)raw;
    if (!self->provider_stream->core || self->provider_stream->core->bufsize < frames ||
        !TriggerStream_getData(self->input_stream))
    {
        PyErr_SetString(PyExc_ValueError, "Trigger source has no data or its block is too short.");
        Py_DECREF(self);
        return NULL;
    }

    Py_INCREF(input);
    self->input = input;
    asig_stream_init(&self->source, frames, TriggerStream_getData(self->input_stream), NULL, NULL);
    asig_status status = asig_output_init(
        &self->dsp,
        asig_server_get_sample_rate(&((Server *)self->server)->dsp),
        frames,
        &self->source,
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
            PyErr_SetString(PyExc_ValueError, "Invalid trigger view configuration.");
        }

        Py_DECREF(self);
        return NULL;
    }

    Stream_bindCore(self->stream, &self->dsp.base.stream);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TriggerDummy_compute_next_data_frame));
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    asig_object_play(&self->dsp.base);
    return (PyObject *)self;
}

static PyObject *TriggerDummy_get_mul(TriggerDummy *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int TriggerDummy_set_mul(TriggerDummy *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger parameters.");
        return -1;
    }

    PyObject *result = TriggerDummy_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *TriggerDummy_get_add(TriggerDummy *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int TriggerDummy_set_add(TriggerDummy *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger parameters.");
        return -1;
    }

    PyObject *result = TriggerDummy_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

/* Native-backed parameter descriptors. */
static PyGetSetDef TriggerDummy_getset[] =
{
    {"mul", (getter)TriggerDummy_get_mul, (setter)TriggerDummy_set_mul, "mul parameter.", NULL},
    {"add", (getter)TriggerDummy_get_add, (setter)TriggerDummy_set_add, "add parameter.", NULL},
    {NULL}
};

/* Python lifetime references exposed for compatibility. */
static PyMemberDef TriggerDummy_members[] =
{
    {"server", T_OBJECT_EX, offsetof(TriggerDummy, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(TriggerDummy, stream), READONLY, "Scheduling stream."},
    {NULL}
};

/* Python methods for the concrete trigger adapter. */
static PyMethodDef TriggerDummy_methods[] =
{
    {"getServer", (PyCFunction)TriggerDummy_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TriggerDummy_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)TriggerDummy_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)TriggerDummy_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)TriggerDummy_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)TriggerDummy_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)TriggerDummy_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)TriggerDummy_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};
/* Python type callbacks for the concrete trigger adapter. */
static PyType_Slot TriggerDummyType_slots[] =
{
    {Py_tp_dealloc, TriggerDummy_dealloc},
    {Py_tp_doc, "TriggerDummy objects. Sends trigger at the end of playback."},
    {Py_tp_traverse, TriggerDummy_traverse},
    {Py_tp_clear, TriggerDummy_clear},
    {Py_tp_methods, TriggerDummy_methods},
    {Py_tp_members, TriggerDummy_members},
    {Py_tp_getset, TriggerDummy_getset},
    {Py_nb_add, TriggerDummy_add},
    {Py_nb_subtract, TriggerDummy_sub},
    {Py_nb_multiply, TriggerDummy_multiply},
    {Py_nb_true_divide, TriggerDummy_div},
    {Py_nb_inplace_add, TriggerDummy_inplace_add},
    {Py_nb_inplace_subtract, TriggerDummy_inplace_sub},
    {Py_nb_inplace_multiply, TriggerDummy_inplace_multiply},
    {Py_nb_inplace_true_divide, TriggerDummy_inplace_div},
    {Py_tp_new, TriggerDummy_new},
    {0, NULL}
};

/* Heap type definition for the concrete trigger adapter. */
static PyType_Spec TriggerDummyType_spec =
{
    "_pyo.TriggerDummy_base",
    sizeof(TriggerDummy),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TriggerDummyType_slots
};

PyTypeObject *
PyoCreateTriggerDummyType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TriggerDummyType_spec, NULL);
}
