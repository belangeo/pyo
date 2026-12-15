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

/* Translate native preparation/connection failures into a Python exception. */
static int harmonizer_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid Harmonizer rate, block size, window or stream connection.");
    }

    return -1;
}

/* Prepare a retained audio source before committing a native connection. */
static int harmonizer_input(AsigParameter *reference, PyObject *object, int frames)
{
    reference->stream = Asig_GetStream(object, frames);
    if (!reference->stream)
    {
        return -1;
    }

    reference->object = Py_NewRef(object);

    return 0;
}

/* Python source ownership and the concrete native pitch shifter. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter transpo;
    AsigParameter feedback;
    asig_harmonizer dsp;
} Harmonizer;

static void Harmonizer_compute(Harmonizer *self)
{
    asig_harmonizer_process(&self->dsp);
}

static int Harmonizer_traverse(Harmonizer *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->transpo.object);
    Py_VISIT(self->transpo.stream);
    Py_VISIT(self->feedback.object);
    Py_VISIT(self->feedback.stream);

    return 0;
}

static int Harmonizer_clear(Harmonizer *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_harmonizer_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->transpo);
    Asig_ClearParameter(&self->feedback);
    Py_CLEAR(self->server);

    return 0;
}

static void Harmonizer_dealloc(Harmonizer *self)
{
    pyo_GC_UNTRACK(self);
    Harmonizer_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Harmonizer_getServer(Harmonizer *self)
{
    GET_SERVER
}

static PyObject *Harmonizer_getStream(Harmonizer *self)
{
    GET_STREAM
}

static PyObject *Harmonizer_play(Harmonizer *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Harmonizer_stop(Harmonizer *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Harmonizer_setMul(Harmonizer *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Harmonizer_setAdd(Harmonizer *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Harmonizer_setDiv(Harmonizer *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Harmonizer_setSub(Harmonizer *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Harmonizer_multiply(Harmonizer *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Harmonizer_add(Harmonizer *self, PyObject *arg)
{
    ADD
}

static PyObject *Harmonizer_sub(Harmonizer *self, PyObject *arg)
{
    SUB
}

static PyObject *Harmonizer_div(Harmonizer *self, PyObject *arg)
{
    DIV
}

static PyObject *Harmonizer_inplace_multiply(Harmonizer *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Harmonizer_inplace_add(Harmonizer *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Harmonizer_inplace_sub(Harmonizer *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Harmonizer_inplace_div(Harmonizer *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Harmonizer_get_mul(Harmonizer *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Harmonizer_set_mul(Harmonizer *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Harmonizer_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Harmonizer_get_add(Harmonizer *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Harmonizer_set_add(Harmonizer *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Harmonizer_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Harmonizer_out(Harmonizer *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Harmonizer_reset(Harmonizer *self)
{
    asig_harmonizer_reset(&self->dsp);
    Py_RETURN_NONE;
}

static void Harmonizer_apply_transpo(void *object, double value, const asig_stream *source)
{
    harmonizer_error(asig_harmonizer_set_transpo(object, value, source));
}

static PyObject *Harmonizer_setTranspo(Harmonizer *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->transpo, Harmonizer_apply_transpo, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Harmonizer_get_transpo(Harmonizer *self, void *closure)
{
    return Asig_GetParameter(&self->transpo, self->dsp.transpo);
}

static int Harmonizer_set_transpo(Harmonizer *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete transpo.");

        return -1;
    }

    PyObject *result = Harmonizer_setTranspo(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Harmonizer_apply_feedback(void *object, double value, const asig_stream *source)
{
    harmonizer_error(asig_harmonizer_set_feedback(object, value, source));
}

static PyObject *Harmonizer_setFeedback(Harmonizer *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->feedback, Harmonizer_apply_feedback, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Harmonizer_get_feedback(Harmonizer *self, void *closure)
{
    return Asig_GetParameter(&self->feedback, self->dsp.feedback);
}

static int Harmonizer_set_feedback(Harmonizer *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete feedback.");

        return -1;
    }

    PyObject *result = Harmonizer_setFeedback(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Harmonizer_get_input(Harmonizer *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int Harmonizer_set_input(Harmonizer *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (harmonizer_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (harmonizer_error(asig_harmonizer_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *Harmonizer_setInput(Harmonizer *self, PyObject *arg)
{
    if (Harmonizer_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Harmonizer_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *transpo = NULL, *feedback = NULL, *mul = NULL, *add = NULL;
    MYFLT winsize = 0.1;
    /* Existing base-object constructor keyword order. */
    static char *keywords[] = {"input", "transpo", "feedback", "winsize", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        TYPE_O_OOFOO,
        keywords,
        &input,
        &transpo,
        &feedback,
        &winsize,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Harmonizer *self = (Harmonizer *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (harmonizer_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_harmonizer_init_from_server(&self->dsp, server, self->input.stream->core, NULL);
    if (harmonizer_error(status) < 0 || harmonizer_error(asig_harmonizer_set_winsize(&self->dsp, winsize)) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Harmonizer_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (transpo)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setTranspo", transpo);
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

static PyObject *Harmonizer_get_winsize(Harmonizer *self, void *closure)
{
    return PyFloat_FromDouble(self->dsp.winsize);
}

static int Harmonizer_set_winsize(Harmonizer *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete winsize.");

        return -1;
    }

    double seconds = PyFloat_AsDouble(value);
    if (PyErr_Occurred())
    {
        return -1;
    }

    return harmonizer_error(asig_harmonizer_set_winsize(&self->dsp, seconds));
}

static PyObject *Harmonizer_setWinsize(Harmonizer *self, PyObject *arg)
{
    if (Harmonizer_set_winsize(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Native-backed properties and immutable binding identities for Harmonizer. */
static PyGetSetDef Harmonizer_getset[] = {
    {"input", (getter)Harmonizer_get_input, (setter)Harmonizer_set_input, NULL, NULL},
    {"transpo", (getter)Harmonizer_get_transpo, (setter)Harmonizer_set_transpo, NULL, NULL},
    {"feedback", (getter)Harmonizer_get_feedback, (setter)Harmonizer_set_feedback, NULL, NULL},
    {"mul", (getter)Harmonizer_get_mul, (setter)Harmonizer_set_mul, NULL, NULL},
    {"add", (getter)Harmonizer_get_add, (setter)Harmonizer_set_add, NULL, NULL},
    {"winsize", (getter)Harmonizer_get_winsize, (setter)Harmonizer_set_winsize, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Harmonizer. */
static PyMemberDef Harmonizer_members[] = {
    {"server", T_OBJECT_EX, offsetof(Harmonizer, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Harmonizer, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Harmonizer. */
static PyMethodDef Harmonizer_methods[] = {
    {"getServer", (PyCFunction)Harmonizer_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Harmonizer_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Harmonizer_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Harmonizer_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Harmonizer_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Harmonizer_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Harmonizer_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)Harmonizer_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)Harmonizer_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)Harmonizer_setInput, METH_O, "setInput."},
    {"setTranspo", (PyCFunction)Harmonizer_setTranspo, METH_O, "setTranspo."},
    {"setFeedback", (PyCFunction)Harmonizer_setFeedback, METH_O, "setFeedback."},
    {"setWinsize", (PyCFunction)Harmonizer_setWinsize, METH_O, "Set the window duration in seconds."},
    {"reset", (PyCFunction)Harmonizer_reset, METH_NOARGS, "reset."},
    {NULL}
};

/* Python heap type slots for Harmonizer. */
static PyType_Slot HarmonizerType_slots[] = {
    {Py_tp_doc, "Harmonizer objects. Jezar's Harmonizer ."},
    {Py_tp_dealloc, Harmonizer_dealloc},
    {Py_tp_traverse, Harmonizer_traverse},
    {Py_tp_clear, Harmonizer_clear},
    {Py_tp_methods, Harmonizer_methods},
    {Py_tp_members, Harmonizer_members},
    {Py_tp_getset, Harmonizer_getset},
    {Py_tp_new, Harmonizer_new},
    {Py_nb_multiply, Harmonizer_multiply},
    {Py_nb_add, Harmonizer_add},
    {Py_nb_subtract, Harmonizer_sub},
    {Py_nb_true_divide, Harmonizer_div},
    {Py_nb_inplace_multiply, Harmonizer_inplace_multiply},
    {Py_nb_inplace_add, Harmonizer_inplace_add},
    {Py_nb_inplace_subtract, Harmonizer_inplace_sub},
    {Py_nb_inplace_true_divide, Harmonizer_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Harmonizer. */
static PyType_Spec HarmonizerType_spec = {
    "_pyo.Harmonizer_base", sizeof(Harmonizer), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, HarmonizerType_slots
};

PyTypeObject *PyoCreateHarmonizerType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &HarmonizerType_spec, NULL);
}
