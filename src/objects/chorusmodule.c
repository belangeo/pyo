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

/* Python lifetime references and the owned native chorus processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter feedback;
    AsigParameter depth;
    AsigParameter mix;
    asig_chorus dsp;
} Chorus;

static void Chorus_applyFeedback(void *context, double value, const asig_stream *source)
{
    asig_chorus *object = context;
    if (source)
        asig_chorus_set_feedback_stream(object, source);
    else
        asig_chorus_set_feedback(object, value);
}

static void Chorus_applyDepth(void *context, double value, const asig_stream *source)
{
    asig_chorus *object = context;
    if (source)
        asig_chorus_set_depth_stream(object, source);
    else
        asig_chorus_set_depth(object, value);
}

static void Chorus_applyMix(void *context, double value, const asig_stream *source)
{
    asig_chorus *object = context;
    if (source)
        asig_chorus_set_mix_stream(object, source);
    else
        asig_chorus_set_mix(object, value);
}

static void Chorus_compute_next_data_frame(Chorus *self)
{
    asig_chorus_process(&self->dsp);
}

static int Chorus_traverse(Chorus *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->feedback.object);
    Py_VISIT(self->feedback.stream);
    Py_VISIT(self->depth.object);
    Py_VISIT(self->depth.stream);
    Py_VISIT(self->mix.object);
    Py_VISIT(self->mix.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    return 0;
}

static int Chorus_clear(Chorus *self)
{
    if (self->server && self->stream)
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    if (self->stream)
        Stream_unbindCore(self->stream);
    asig_chorus_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->feedback);
    Asig_ClearParameter(&self->depth);
    Asig_ClearParameter(&self->mix);
    return 0;
}

static void Chorus_dealloc(Chorus *self)
{
    pyo_GC_UNTRACK(self);
    Chorus_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject*)self);
}

static PyObject *Chorus_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    asig_status status;
    PyObject *inputtmp, *depthtmp = NULL, *feedbacktmp = NULL, *mixtmp = NULL, *multmp = NULL, *addtmp = NULL;
    Chorus *self;
    self = (Chorus *)type->tp_alloc(type, 0);
    if (self == NULL)
        return NULL;

    INIT_OBJECT_COMMON_DSP
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Chorus_compute_next_data_frame));

    static char *kwlist[] = {"input", "depth", "feedback", "mix", "mul", "add", NULL};

    if (! PyArg_ParseTupleAndKeywords(args, kwds, "O|OOOOO", kwlist, &inputtmp, &depthtmp, &feedbacktmp, &mixtmp, &multmp, &addtmp))
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input_stream = Asig_GetStream(
        inputtmp,
        asig_server_get_buffer_size(&((Server *)self->server)->dsp)
    );
    if (!self->input_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input = Py_NewRef(inputtmp);
    if (!PyObject_TypeCheck((PyObject *)self->input_stream,
            PyoType_GetCurrent(PYO_RUNTIME_TYPE_STREAM)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected an initialized audio stream.");
        Py_DECREF(self);
        return NULL;
    }

    status = asig_chorus_init_from_server(&self->dsp, &((Server *)self->server)->dsp, self->input_stream->core, NULL);
    if (status != ASIG_OK)
    {
        if (status == ASIG_OUT_OF_MEMORY)
            PyErr_NoMemory();
        else
            PyErr_SetString(PyExc_ValueError, "Unsupported Chorus sample rate.");
        Py_DECREF(self);
        return NULL;
    }

    Stream_bindCore(self->stream, asig_chorus_get_stream(&self->dsp));

    if (depthtmp)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDepth", depthtmp);
    }

    if (feedbacktmp)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFeedback", feedbacktmp);
    }

    if (mixtmp)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMix", mixtmp);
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

static PyObject *Chorus_getServer(Chorus *self)
{
    GET_SERVER
};

static PyObject *Chorus_getStream(Chorus *self)
{
    GET_STREAM
};

static PyObject *Chorus_setMul(Chorus *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
};

static PyObject *Chorus_setAdd(Chorus *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
};

static PyObject *Chorus_setSub(Chorus *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
};

static PyObject *Chorus_setDiv(Chorus *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
};

static PyObject *Chorus_play(Chorus *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Chorus_out(Chorus *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Chorus_stop(Chorus *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Chorus_multiply(Chorus *self, PyObject *arg)
{
    MULTIPLY
};

static PyObject *Chorus_inplace_multiply(Chorus *self, PyObject *arg)
{
    INPLACE_MULTIPLY
};

static PyObject *Chorus_add(Chorus *self, PyObject *arg)
{
    ADD
};

static PyObject *Chorus_inplace_add(Chorus *self, PyObject *arg)
{
    INPLACE_ADD
};

static PyObject *Chorus_sub(Chorus *self, PyObject *arg)
{
    SUB
};

static PyObject *Chorus_inplace_sub(Chorus *self, PyObject *arg)
{
    INPLACE_SUB
};

static PyObject *Chorus_div(Chorus *self, PyObject *arg)
{
    DIV
};

static PyObject *Chorus_inplace_div(Chorus *self, PyObject *arg)
{
    INPLACE_DIV
};

static PyObject *Chorus_reset(Chorus *self)
{
    asig_chorus_reset(&self->dsp);

    Py_RETURN_NONE;
}

static PyObject *Chorus_setDepth(Chorus *self, PyObject *arg)
{
    return Asig_SetParameter(
        arg,
        &self->depth,
        Chorus_applyDepth,
        &self->dsp,
        self->dsp.base.bufsize
    );
}

static PyObject *Chorus_setFeedback(Chorus *self, PyObject *arg)
{
    return Asig_SetParameter(
        arg,
        &self->feedback,
        Chorus_applyFeedback,
        &self->dsp,
        self->dsp.base.bufsize
    );
}

static PyObject *Chorus_setMix(Chorus *self, PyObject *arg)
{
    return Asig_SetParameter(
        arg,
        &self->mix,
        Chorus_applyMix,
        &self->dsp,
        self->dsp.base.bufsize
    );
}

static PyObject *Chorus_getMulAttribute(Chorus *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Chorus_setMulAttribute(Chorus *self, PyObject *value, void *closure)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");
        return -1;
    }

    PyObject *result = Chorus_setMul(self, value);
    if (result == NULL)
        return -1;
    Py_DECREF(result);
    return 0;
}

static PyObject *Chorus_getAddAttribute(Chorus *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Chorus_setAddAttribute(Chorus *self, PyObject *value, void *closure)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");
        return -1;
    }

    PyObject *result = Chorus_setAdd(self, value);
    if (result == NULL)
        return -1;
    Py_DECREF(result);
    return 0;
}

static PyObject *Chorus_getFeedbackAttribute(Chorus *self, void *closure)
{
    return Asig_GetParameter(&self->feedback, self->dsp.feedback);
}

static int Chorus_setFeedbackAttribute(Chorus *self, PyObject *value, void *closure)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete feedback.");
        return -1;
    }

    PyObject *result = Chorus_setFeedback(self, value);
    if (result == NULL)
        return -1;
    Py_DECREF(result);
    return 0;
}

static PyObject *Chorus_getDepthAttribute(Chorus *self, void *closure)
{
    return Asig_GetParameter(&self->depth, self->dsp.depth);
}

static int Chorus_setDepthAttribute(Chorus *self, PyObject *value, void *closure)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete depth.");
        return -1;
    }

    PyObject *result = Chorus_setDepth(self, value);
    if (result == NULL)
        return -1;
    Py_DECREF(result);
    return 0;
}

static PyObject *Chorus_getMixAttribute(Chorus *self, void *closure)
{
    return Asig_GetParameter(&self->mix, self->dsp.mix);
}

static int Chorus_setMixAttribute(Chorus *self, PyObject *value, void *closure)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mix.");
        return -1;
    }

    PyObject *result = Chorus_setMix(self, value);
    if (result == NULL)
        return -1;
    Py_DECREF(result);
    return 0;
}

/* Python properties backed by native parameter state. */
static PyGetSetDef Chorus_getset[] = {
    {"mul", (getter)Chorus_getMulAttribute, (setter)Chorus_setMulAttribute, NULL, NULL},
    {"add", (getter)Chorus_getAddAttribute, (setter)Chorus_setAddAttribute, NULL, NULL},
    {"feedback", (getter)Chorus_getFeedbackAttribute, (setter)Chorus_setFeedbackAttribute, NULL, NULL},
    {"depth", (getter)Chorus_getDepthAttribute, (setter)Chorus_setDepthAttribute, NULL, NULL},
    {"mix", (getter)Chorus_getMixAttribute, (setter)Chorus_setMixAttribute, NULL, NULL},
    {NULL}
};

/* Python-visible object lifetime references. */
static PyMemberDef Chorus_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Chorus, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Chorus, stream), 0, "Stream object."},
    {"input", T_OBJECT_EX, offsetof(Chorus, input), 0, "Input sound object."},
    {NULL}  /* Sentinel */
};

/* Methods exposed by the Python audio object. */
static PyMethodDef Chorus_methods[] =
{
    {"getServer", (PyCFunction)Chorus_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Chorus_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Chorus_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Chorus_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Chorus_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"reset", (PyCFunction)Chorus_reset, METH_NOARGS, "Reset the delay line."},
    {"setFeedback", (PyCFunction)Chorus_setFeedback, METH_O, "Sets feedback value between 0 -> 1."},
    {"setDepth", (PyCFunction)Chorus_setDepth, METH_O, "Sets chorus depth."},
    {"setMix", (PyCFunction)Chorus_setMix, METH_O, "Sets balance between dry and wet signals."},
    {"setMul", (PyCFunction)Chorus_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Chorus_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Chorus_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Chorus_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python type lifecycle, attribute and arithmetic slots. */
static PyType_Slot ChorusType_slots[] =
{
    {Py_tp_dealloc, Chorus_dealloc},
    {Py_tp_doc, "Chorus objects. 8 delay lines chorus."},
    {Py_tp_traverse, Chorus_traverse},
    {Py_tp_clear, Chorus_clear},
    {Py_tp_methods, Chorus_methods},
    {Py_tp_members, Chorus_members},
    {Py_tp_getset, Chorus_getset},
    {Py_nb_add, Chorus_add},
    {Py_nb_subtract, Chorus_sub},
    {Py_nb_multiply, Chorus_multiply},
    {Py_nb_true_divide, Chorus_div},
    {Py_nb_inplace_add, Chorus_inplace_add},
    {Py_nb_inplace_subtract, Chorus_inplace_sub},
    {Py_nb_inplace_multiply, Chorus_inplace_multiply},
    {Py_nb_inplace_true_divide, Chorus_inplace_div},
    {Py_tp_new, Chorus_new},
    {0, NULL}
};

/* Python type name, instance size and supported lifecycle slots. */
static PyType_Spec ChorusType_spec =
{
    "_pyo.Chorus_base",
    sizeof(Chorus),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    ChorusType_slots
};

PyTypeObject *PyoCreateChorusType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ChorusType_spec, NULL);
}
