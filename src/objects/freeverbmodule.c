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
static int freeverb_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid Freeverb sample rate, block size or stream connection.");
    }

    return -1;
}

/* Prepare a retained audio source before committing a native connection. */
static int freeverb_input(AsigParameter *reference, PyObject *object, int frames)
{
    reference->stream = Asig_GetStream(object, frames);
    if (!reference->stream)
    {
        return -1;
    }

    reference->object = Py_NewRef(object);

    return 0;
}

/* Python source ownership and the concrete native reverb instance. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter size;
    AsigParameter damp;
    AsigParameter mix;
    asig_freeverb dsp;
} Freeverb;

static void Freeverb_compute(Freeverb *self)
{
    asig_freeverb_process(&self->dsp);
}

static int Freeverb_traverse(Freeverb *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->size.object);
    Py_VISIT(self->size.stream);
    Py_VISIT(self->damp.object);
    Py_VISIT(self->damp.stream);
    Py_VISIT(self->mix.object);
    Py_VISIT(self->mix.stream);

    return 0;
}

static int Freeverb_clear(Freeverb *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_freeverb_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->size);
    Asig_ClearParameter(&self->damp);
    Asig_ClearParameter(&self->mix);
    Py_CLEAR(self->server);

    return 0;
}

static void Freeverb_dealloc(Freeverb *self)
{
    pyo_GC_UNTRACK(self);
    Freeverb_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Freeverb_getServer(Freeverb *self)
{
    GET_SERVER
}

static PyObject *Freeverb_getStream(Freeverb *self)
{
    GET_STREAM
}

static PyObject *Freeverb_play(Freeverb *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Freeverb_stop(Freeverb *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Freeverb_setMul(Freeverb *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Freeverb_setAdd(Freeverb *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Freeverb_setDiv(Freeverb *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Freeverb_setSub(Freeverb *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Freeverb_multiply(Freeverb *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Freeverb_add(Freeverb *self, PyObject *arg)
{
    ADD
}

static PyObject *Freeverb_sub(Freeverb *self, PyObject *arg)
{
    SUB
}

static PyObject *Freeverb_div(Freeverb *self, PyObject *arg)
{
    DIV
}

static PyObject *Freeverb_inplace_multiply(Freeverb *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Freeverb_inplace_add(Freeverb *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Freeverb_inplace_sub(Freeverb *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Freeverb_inplace_div(Freeverb *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Freeverb_get_mul(Freeverb *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Freeverb_set_mul(Freeverb *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Freeverb_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Freeverb_get_add(Freeverb *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Freeverb_set_add(Freeverb *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Freeverb_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Freeverb_out(Freeverb *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Freeverb_reset(Freeverb *self)
{
    asig_freeverb_reset(&self->dsp);
    Py_RETURN_NONE;
}

static void Freeverb_apply_size(void *object, double value, const asig_stream *source)
{
    freeverb_error(asig_freeverb_set_size(object, value, source));
}

static PyObject *Freeverb_setSize(Freeverb *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->size, Freeverb_apply_size, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Freeverb_get_size(Freeverb *self, void *closure)
{
    return Asig_GetParameter(&self->size, self->dsp.size);
}

static int Freeverb_set_size(Freeverb *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete size.");

        return -1;
    }

    PyObject *result = Freeverb_setSize(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Freeverb_apply_damp(void *object, double value, const asig_stream *source)
{
    freeverb_error(asig_freeverb_set_damp(object, value, source));
}

static PyObject *Freeverb_setDamp(Freeverb *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->damp, Freeverb_apply_damp, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Freeverb_get_damp(Freeverb *self, void *closure)
{
    return Asig_GetParameter(&self->damp, self->dsp.damp);
}

static int Freeverb_set_damp(Freeverb *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete damp.");

        return -1;
    }

    PyObject *result = Freeverb_setDamp(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Freeverb_apply_mix(void *object, double value, const asig_stream *source)
{
    freeverb_error(asig_freeverb_set_mix(object, value, source));
}

static PyObject *Freeverb_setMix(Freeverb *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->mix, Freeverb_apply_mix, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Freeverb_get_mix(Freeverb *self, void *closure)
{
    return Asig_GetParameter(&self->mix, self->dsp.mix);
}

static int Freeverb_set_mix(Freeverb *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mix.");

        return -1;
    }

    PyObject *result = Freeverb_setMix(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Freeverb_get_input(Freeverb *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int Freeverb_set_input(Freeverb *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (freeverb_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (freeverb_error(asig_freeverb_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *Freeverb_setInput(Freeverb *self, PyObject *arg)
{
    if (Freeverb_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Freeverb_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *size = NULL, *damp = NULL, *mix = NULL, *mul = NULL, *add = NULL;
    /* Existing base-object constructor keyword order. */
    static char *keywords[] = {"input", "size", "damp", "mix", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOOO",
        keywords,
        &input,
        &size,
        &damp,
        &mix,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Freeverb *self = (Freeverb *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (freeverb_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_freeverb_init_from_server(&self->dsp, server, self->input.stream->core, NULL);
    if (freeverb_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Freeverb_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (size)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setSize", size);
    }

    if (damp)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDamp", damp);
    }

    if (mix)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMix", mix);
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

    /* Preserve per-object seeding and one shared RNG draw; the old integer delay offset was always zero. */
    if (Server_generateSeed((Server *)self->server, FREEVERB_ID) < 0)
    {
        PyErr_SetString(PyExc_RuntimeError, "Cannot initialize Freeverb random sequence.");
        Py_DECREF(self);

        return NULL;
    }

    (void)pyorand();

    return (PyObject *)self;
}

/* Native-backed properties and immutable binding identities for Freeverb. */
static PyGetSetDef Freeverb_getset[] = {
    {"input", (getter)Freeverb_get_input, (setter)Freeverb_set_input, NULL, NULL},
    {"size", (getter)Freeverb_get_size, (setter)Freeverb_set_size, NULL, NULL},
    {"damp", (getter)Freeverb_get_damp, (setter)Freeverb_set_damp, NULL, NULL},
    {"mix", (getter)Freeverb_get_mix, (setter)Freeverb_set_mix, NULL, NULL},
    {"mul", (getter)Freeverb_get_mul, (setter)Freeverb_set_mul, NULL, NULL},
    {"add", (getter)Freeverb_get_add, (setter)Freeverb_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Freeverb. */
static PyMemberDef Freeverb_members[] = {
    {"server", T_OBJECT_EX, offsetof(Freeverb, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Freeverb, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Freeverb. */
static PyMethodDef Freeverb_methods[] = {
    {"getServer", (PyCFunction)Freeverb_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Freeverb_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Freeverb_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Freeverb_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Freeverb_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Freeverb_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Freeverb_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)Freeverb_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)Freeverb_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)Freeverb_setInput, METH_O, "setInput."},
    {"setSize", (PyCFunction)Freeverb_setSize, METH_O, "setSize."},
    {"setDamp", (PyCFunction)Freeverb_setDamp, METH_O, "setDamp."},
    {"setMix", (PyCFunction)Freeverb_setMix, METH_O, "setMix."},
    {"reset", (PyCFunction)Freeverb_reset, METH_NOARGS, "reset."},
    {NULL}
};

/* Python heap type slots for Freeverb. */
static PyType_Slot FreeverbType_slots[] = {
    {Py_tp_doc, "Freeverb objects. Jezar's Freeverb ."},
    {Py_tp_dealloc, Freeverb_dealloc},
    {Py_tp_traverse, Freeverb_traverse},
    {Py_tp_clear, Freeverb_clear},
    {Py_tp_methods, Freeverb_methods},
    {Py_tp_members, Freeverb_members},
    {Py_tp_getset, Freeverb_getset},
    {Py_tp_new, Freeverb_new},
    {Py_nb_multiply, Freeverb_multiply},
    {Py_nb_add, Freeverb_add},
    {Py_nb_subtract, Freeverb_sub},
    {Py_nb_true_divide, Freeverb_div},
    {Py_nb_inplace_multiply, Freeverb_inplace_multiply},
    {Py_nb_inplace_add, Freeverb_inplace_add},
    {Py_nb_inplace_subtract, Freeverb_inplace_sub},
    {Py_nb_inplace_true_divide, Freeverb_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Freeverb. */
static PyType_Spec FreeverbType_spec = {
    "_pyo.Freeverb_base", sizeof(Freeverb), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, FreeverbType_slots
};

PyTypeObject *PyoCreateFreeverbType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &FreeverbType_spec, NULL);
}
