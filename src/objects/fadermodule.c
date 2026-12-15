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
#include <stdint.h>

#include "structmember.h"
#include "pyomodule.h"
#include "streammodule.h"
#include "servermodule.h"
#include "dummymodule.h"

#include "asigmodule.h"

/* Report native preparation errors without committing Python references. */
static int fader_status(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid envelope configuration or points.");
    }

    return -1;
}

/* Snapshot Python point tuples before converting potentially effectful numeric objects. */
static double *fader_points(PyObject *value, int *count)
{
    if (!PyList_Check(value))
    {
        PyErr_SetString(PyExc_TypeError, "The points list must be a list of tuples.");

        return NULL;
    }

    PyObject *snapshot = PyList_AsTuple(value);
    if (!snapshot)
    {
        return NULL;
    }

    Py_ssize_t length = PyTuple_GET_SIZE(snapshot);
    if (length <= 0 || length > INT_MAX || (size_t)length > SIZE_MAX / (2 * sizeof(double)))
    {
        Py_DECREF(snapshot);
        PyErr_SetString(PyExc_ValueError, "The points list must be nonempty and representable.");

        return NULL;
    }

    double *points = PyMem_RawMalloc((size_t)length * 2 * sizeof(*points));
    if (!points)
    {
        Py_DECREF(snapshot);
        PyErr_NoMemory();

        return NULL;
    }

    for (Py_ssize_t i = 0; i < length; ++i)
    {
        PyObject *point = PyTuple_GET_ITEM(snapshot, i);
        if (!PyTuple_Check(point) || PyTuple_GET_SIZE(point) < 2)
        {
            PyErr_SetString(PyExc_TypeError, "Each point must be a tuple containing time and value.");
            PyMem_RawFree(points);
            Py_DECREF(snapshot);

            return NULL;
        }

        points[i] = PyFloat_AsDouble(PyTuple_GET_ITEM(point, 0));
        if (!PyErr_Occurred())
        {
            points[length + i] = PyFloat_AsDouble(PyTuple_GET_ITEM(point, 1));
        }

        if (PyErr_Occurred())
        {
            PyMem_RawFree(points);
            Py_DECREF(snapshot);

            return NULL;
        }
    }

    Py_DECREF(snapshot);
    *count = (int)length;

    return points;
}

/* Python source references and owned native fader processor. */
typedef struct
{
    asig_audio_HEAD
    asig_fader dsp;
} Fader;

static void Fader_compute_next_data_frame(Fader *self)
{
    asig_fader_process(&self->dsp);
}

static int Fader_traverse(Fader *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Fader_clear(Fader *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_fader_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);

    return 0;
}

static void Fader_dealloc(Fader *self)
{
    pyo_GC_UNTRACK(self);
    Fader_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Fader_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    double fadein = 0.01;
    double fadeout = 0.1;
    double dur = 0;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"fadein", "fadeout", "dur", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "|dddOO",
        keywords,
        &fadein,
        &fadeout,
        &dur,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Fader *self = (Fader *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_status status = asig_fader_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        NULL
    );
    if (fader_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_fader_set_fadein(&self->dsp, fadein);
    asig_fader_set_fadeout(&self->dsp, fadeout);
    asig_fader_set_dur(&self->dsp, dur);
    asig_fader_refresh_mode(&self->dsp);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Fader_compute_next_data_frame));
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

static PyObject *Fader_getServer(Fader *self)
{
    GET_SERVER
}

static PyObject *Fader_getStream(Fader *self)
{
    GET_STREAM
}

static PyObject *Fader_setMul(Fader *self, PyObject *arg)
{
    PyObject *result = Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
    if (result)
    {
        asig_fader_refresh_mode(&self->dsp);
    }

    return result;
}

static PyObject *Fader_setAdd(Fader *self, PyObject *arg)
{
    PyObject *result = Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
    if (result)
    {
        asig_fader_refresh_mode(&self->dsp);
    }

    return result;
}

static PyObject *Fader_setSub(Fader *self, PyObject *arg)
{
    PyObject *result = Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
    if (result)
    {
        asig_fader_refresh_mode(&self->dsp);
    }

    return result;
}

static PyObject *Fader_setDiv(Fader *self, PyObject *arg)
{
    PyObject *result = Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
    if (result)
    {
        asig_fader_refresh_mode(&self->dsp);
    }

    return result;
}

static PyObject *Fader_play(Fader *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
    if (!result)
    {
        return NULL;
    }

    asig_fader_retrigger(&self->dsp);

    return result;
}

static PyObject *Fader_stop(Fader *self, PyObject *args, PyObject *kwds)
{
    asig_fader_stop(&self->dsp);

    Py_RETURN_NONE;
}

static PyObject *Fader_multiply(Fader *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Fader_inplace_multiply(Fader *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Fader_add(Fader *self, PyObject *arg)
{
    ADD
}

static PyObject *Fader_inplace_add(Fader *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Fader_sub(Fader *self, PyObject *arg)
{
    SUB
}

static PyObject *Fader_inplace_sub(Fader *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Fader_div(Fader *self, PyObject *arg)
{
    DIV
}

static PyObject *Fader_inplace_div(Fader *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Fader_getMulAttribute(Fader *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Fader_setMulAttribute(Fader *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Fader_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Fader_getAddAttribute(Fader *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Fader_setAddAttribute(Fader *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Fader_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Fader_setFadein(Fader *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || fader_status(asig_fader_set_fadein(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Fader_setFadeout(Fader *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || fader_status(asig_fader_set_fadeout(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Fader_setDur(Fader *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || fader_status(asig_fader_set_dur(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Fader_setExp(Fader *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || fader_status(asig_fader_set_exp(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Completion views retain their producer and never own its samples. */
static PyObject *Fader_getTriggerStream(Fader *self)
{
    TriggerStream *stream;
    MAKE_NEW_TRIGGER_STREAM(stream, PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM), NULL);
    if (!stream)
    {
        return NULL;
    }

    TriggerStream_setData(stream, asig_fader_get_trigger(&self->dsp)->data);
    stream->owner = Py_NewRef(self);

    return (PyObject *)stream;
}

static PyObject *Fader_getTriggerAttribute(Fader *self, void *closure)
{
    return Fader_getTriggerStream(self);
}

/* Native-backed arithmetic and retained list/completion properties. */
static PyGetSetDef Fader_getset[] =
{
    {"trig_stream", (getter)Fader_getTriggerAttribute, NULL, NULL, NULL},

    {"mul", (getter)Fader_getMulAttribute, (setter)Fader_setMulAttribute, NULL, NULL},
    {"add", (getter)Fader_getAddAttribute, (setter)Fader_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Envelope PyMemberDef declarations. */
static PyMemberDef Fader_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Fader, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Fader, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Envelope PyMethodDef declarations. */
static PyMethodDef Fader_methods[] =
{
    {"getServer", (PyCFunction)Fader_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Fader_getStream, METH_NOARGS, "Returns stream object."},
    {"_getTriggerStream", (PyCFunction)Fader_getTriggerStream, METH_NOARGS, "Returns trigger stream object."},
    {"play", (PyCFunction)Fader_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Fader_stop, METH_VARARGS | METH_KEYWORDS, "Starts fadeout and stops computing."},
    {"setMul", (PyCFunction)Fader_setMul, METH_O, "Sets Fader mul factor."},
    {"setAdd", (PyCFunction)Fader_setAdd, METH_O, "Sets Fader add factor."},
    {"setSub", (PyCFunction)Fader_setSub, METH_O, "Sets inverse add factor."},
    {"setFadein", (PyCFunction)Fader_setFadein, METH_O, "Sets fadein time in seconds."},
    {"setFadeout", (PyCFunction)Fader_setFadeout, METH_O, "Sets fadeout time in seconds."},
    {"setDur", (PyCFunction)Fader_setDur, METH_O, "Sets duration in seconds (0 means wait for stop method to start fadeout)."},
    {"setExp", (PyCFunction)Fader_setExp, METH_O, "Sets the exponent factor for exponential envelope."},
    {"setDiv", (PyCFunction)Fader_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Envelope PyType_Slot declarations. */
static PyType_Slot FaderType_slots[] =
{
    {Py_tp_dealloc, Fader_dealloc},
    {Py_tp_doc, "Fader objects. Generates fadin and fadeout signal."},
    {Py_tp_traverse, Fader_traverse},
    {Py_tp_clear, Fader_clear},
    {Py_tp_methods, Fader_methods},
    {Py_tp_members, Fader_members},
    {Py_tp_getset, Fader_getset},
    {Py_nb_add, Fader_add},
    {Py_nb_subtract, Fader_sub},
    {Py_nb_multiply, Fader_multiply},
    {Py_nb_true_divide, Fader_div},
    {Py_nb_inplace_add, Fader_inplace_add},
    {Py_nb_inplace_subtract, Fader_inplace_sub},
    {Py_nb_inplace_multiply, Fader_inplace_multiply},
    {Py_nb_inplace_true_divide, Fader_inplace_div},
    {Py_tp_new, Fader_new},
    {0, NULL}
};

/* Envelope PyType_Spec declarations. */
static PyType_Spec FaderType_spec =
{
    "_pyo.Fader_base",
    sizeof(Fader),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    FaderType_slots
};

PyTypeObject *PyoCreateFaderType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &FaderType_spec, NULL);
}

/* Python source references and owned native adsr processor. */
typedef struct
{
    asig_audio_HEAD
    asig_adsr dsp;
} Adsr;

static void Adsr_compute_next_data_frame(Adsr *self)
{
    asig_adsr_process(&self->dsp);
}

static int Adsr_traverse(Adsr *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Adsr_clear(Adsr *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_adsr_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);

    return 0;
}

static void Adsr_dealloc(Adsr *self)
{
    pyo_GC_UNTRACK(self);
    Adsr_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Adsr_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    double attack = 0.01;
    double decay = 0.05;
    double sustain = 0.707;
    double release = 0.1;
    double dur = 0;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"attack", "decay", "sustain", "release", "dur", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "|dddddOO",
        keywords,
        &attack,
        &decay,
        &sustain,
        &release,
        &dur,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Adsr *self = (Adsr *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_status status = asig_adsr_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        NULL
    );
    if (fader_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_adsr_set_attack(&self->dsp, attack);
    asig_adsr_set_decay(&self->dsp, decay);
    asig_adsr_set_sustain(&self->dsp, sustain);
    asig_adsr_set_release(&self->dsp, release);
    asig_adsr_set_dur(&self->dsp, dur);
    asig_adsr_refresh_mode(&self->dsp);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Adsr_compute_next_data_frame));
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

static PyObject *Adsr_getServer(Adsr *self)
{
    GET_SERVER
}

static PyObject *Adsr_getStream(Adsr *self)
{
    GET_STREAM
}

static PyObject *Adsr_setMul(Adsr *self, PyObject *arg)
{
    PyObject *result = Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
    if (result)
    {
        asig_adsr_refresh_mode(&self->dsp);
    }

    return result;
}

static PyObject *Adsr_setAdd(Adsr *self, PyObject *arg)
{
    PyObject *result = Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
    if (result)
    {
        asig_adsr_refresh_mode(&self->dsp);
    }

    return result;
}

static PyObject *Adsr_setSub(Adsr *self, PyObject *arg)
{
    PyObject *result = Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
    if (result)
    {
        asig_adsr_refresh_mode(&self->dsp);
    }

    return result;
}

static PyObject *Adsr_setDiv(Adsr *self, PyObject *arg)
{
    PyObject *result = Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
    if (result)
    {
        asig_adsr_refresh_mode(&self->dsp);
    }

    return result;
}

static PyObject *Adsr_play(Adsr *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
    if (!result)
    {
        return NULL;
    }

    asig_adsr_retrigger(&self->dsp);

    return result;
}

static PyObject *Adsr_stop(Adsr *self, PyObject *args, PyObject *kwds)
{
    asig_adsr_stop(&self->dsp);

    Py_RETURN_NONE;
}

static PyObject *Adsr_multiply(Adsr *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Adsr_inplace_multiply(Adsr *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Adsr_add(Adsr *self, PyObject *arg)
{
    ADD
}

static PyObject *Adsr_inplace_add(Adsr *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Adsr_sub(Adsr *self, PyObject *arg)
{
    SUB
}

static PyObject *Adsr_inplace_sub(Adsr *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Adsr_div(Adsr *self, PyObject *arg)
{
    DIV
}

static PyObject *Adsr_inplace_div(Adsr *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Adsr_getMulAttribute(Adsr *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Adsr_setMulAttribute(Adsr *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Adsr_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Adsr_getAddAttribute(Adsr *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Adsr_setAddAttribute(Adsr *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Adsr_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Adsr_setAttack(Adsr *self, PyObject *arg)
{
    if (!PyNumber_Check(arg))
    {
        Py_RETURN_NONE;
    }

    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || fader_status(asig_adsr_set_attack(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Adsr_setDecay(Adsr *self, PyObject *arg)
{
    if (!PyNumber_Check(arg))
    {
        Py_RETURN_NONE;
    }

    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || fader_status(asig_adsr_set_decay(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Adsr_setSustain(Adsr *self, PyObject *arg)
{
    if (!PyNumber_Check(arg))
    {
        Py_RETURN_NONE;
    }

    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || fader_status(asig_adsr_set_sustain(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Adsr_setRelease(Adsr *self, PyObject *arg)
{
    if (!PyNumber_Check(arg))
    {
        Py_RETURN_NONE;
    }

    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || fader_status(asig_adsr_set_release(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Adsr_setDur(Adsr *self, PyObject *arg)
{
    if (!PyNumber_Check(arg))
    {
        Py_RETURN_NONE;
    }

    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || fader_status(asig_adsr_set_dur(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Adsr_setExp(Adsr *self, PyObject *arg)
{
    if (!PyNumber_Check(arg))
    {
        Py_RETURN_NONE;
    }

    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || fader_status(asig_adsr_set_exp(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Completion views retain their producer and never own its samples. */
static PyObject *Adsr_getTriggerStream(Adsr *self)
{
    TriggerStream *stream;
    MAKE_NEW_TRIGGER_STREAM(stream, PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM), NULL);
    if (!stream)
    {
        return NULL;
    }

    TriggerStream_setData(stream, asig_adsr_get_trigger(&self->dsp)->data);
    stream->owner = Py_NewRef(self);

    return (PyObject *)stream;
}

static PyObject *Adsr_getTriggerAttribute(Adsr *self, void *closure)
{
    return Adsr_getTriggerStream(self);
}

/* Native-backed arithmetic and retained list/completion properties. */
static PyGetSetDef Adsr_getset[] =
{
    {"trig_stream", (getter)Adsr_getTriggerAttribute, NULL, NULL, NULL},

    {"mul", (getter)Adsr_getMulAttribute, (setter)Adsr_setMulAttribute, NULL, NULL},
    {"add", (getter)Adsr_getAddAttribute, (setter)Adsr_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Envelope PyMemberDef declarations. */
static PyMemberDef Adsr_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Adsr, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Adsr, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Envelope PyMethodDef declarations. */
static PyMethodDef Adsr_methods[] =
{
    {"getServer", (PyCFunction)Adsr_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Adsr_getStream, METH_NOARGS, "Returns stream object."},
    {"_getTriggerStream", (PyCFunction)Adsr_getTriggerStream, METH_NOARGS, "Returns trigger stream object."},
    {"play", (PyCFunction)Adsr_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Adsr_stop, METH_VARARGS | METH_KEYWORDS, "Starts fadeout and stops computing."},
    {"setMul", (PyCFunction)Adsr_setMul, METH_O, "Sets Adsr mul factor."},
    {"setAdd", (PyCFunction)Adsr_setAdd, METH_O, "Sets Adsr add factor."},
    {"setSub", (PyCFunction)Adsr_setSub, METH_O, "Sets inverse add factor."},
    {"setAttack", (PyCFunction)Adsr_setAttack, METH_O, "Sets attack time in seconds."},
    {"setDecay", (PyCFunction)Adsr_setDecay, METH_O, "Sets attack time in seconds."},
    {"setSustain", (PyCFunction)Adsr_setSustain, METH_O, "Sets attack time in seconds."},
    {"setRelease", (PyCFunction)Adsr_setRelease, METH_O, "Sets release time in seconds."},
    {"setDur", (PyCFunction)Adsr_setDur, METH_O, "Sets duration in seconds (0 means wait for stop method to start fadeout)."},
    {"setExp", (PyCFunction)Adsr_setExp, METH_O, "Sets the exponent factor for exponential envelope."},
    {"setDiv", (PyCFunction)Adsr_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Envelope PyType_Slot declarations. */
static PyType_Slot AdsrType_slots[] =
{
    {Py_tp_dealloc, Adsr_dealloc},
    {Py_tp_doc, "Adsr objects. Generates Adsr envelope signal."},
    {Py_tp_traverse, Adsr_traverse},
    {Py_tp_clear, Adsr_clear},
    {Py_tp_methods, Adsr_methods},
    {Py_tp_members, Adsr_members},
    {Py_tp_getset, Adsr_getset},
    {Py_nb_add, Adsr_add},
    {Py_nb_subtract, Adsr_sub},
    {Py_nb_multiply, Adsr_multiply},
    {Py_nb_true_divide, Adsr_div},
    {Py_nb_inplace_add, Adsr_inplace_add},
    {Py_nb_inplace_subtract, Adsr_inplace_sub},
    {Py_nb_inplace_multiply, Adsr_inplace_multiply},
    {Py_nb_inplace_true_divide, Adsr_inplace_div},
    {Py_tp_new, Adsr_new},
    {0, NULL}
};

/* Envelope PyType_Spec declarations. */
static PyType_Spec AdsrType_spec =
{
    "_pyo.Adsr_base",
    sizeof(Adsr),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    AdsrType_slots
};

PyTypeObject *PyoCreateAdsrType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &AdsrType_spec, NULL);
}

/* Python source references and owned native linseg processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *pointslist;
    asig_linseg dsp;
} Linseg;

/* Prepare replacement storage transactionally, retaining active numerical history. */
static int Linseg_preparePoints(Linseg *self, PyObject *value)
{
    int count;
    double *points = fader_points(value, &count);
    if (!points)
    {
        return -1;
    }

    asig_status status = asig_linseg_set_points(&self->dsp, points, points + count, count);
    PyMem_RawFree(points);

    return fader_status(status);
}

static void Linseg_compute_next_data_frame(Linseg *self)
{
    asig_linseg_process(&self->dsp);
}

static int Linseg_traverse(Linseg *self, visitproc visit, void *arg)
{
    Py_VISIT(self->pointslist);
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Linseg_clear(Linseg *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_linseg_destroy(&self->dsp);
    Py_CLEAR(self->pointslist);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);

    return 0;
}

static void Linseg_dealloc(Linseg *self)
{
    pyo_GC_UNTRACK(self);
    Linseg_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Linseg_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *pointslist;
    int loop = 0;
    int init_to_first_value = 0;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"list", "loop", "initToFirstVal", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|iiOO",
        keywords,
        &pointslist,
        &loop,
        &init_to_first_value,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Linseg *self = (Linseg *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    int count;
    double *points = fader_points(pointslist, &count);
    if (!points)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_linseg_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        points,
        points + count,
        count,
        loop,
        init_to_first_value,
        NULL
    );
    PyMem_RawFree(points);
    if (fader_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->pointslist = Py_NewRef(pointslist);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Linseg_compute_next_data_frame));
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

static PyObject *Linseg_getServer(Linseg *self)
{
    GET_SERVER
}

static PyObject *Linseg_getStream(Linseg *self)
{
    GET_STREAM
}

static PyObject *Linseg_setMul(Linseg *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Linseg_setAdd(Linseg *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Linseg_setSub(Linseg *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Linseg_setDiv(Linseg *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Linseg_play(Linseg *self, PyObject *args, PyObject *kwds)
{
    if (self->dsp.new_list && Linseg_preparePoints(self, self->pointslist) < 0)
    {
        return NULL;
    }

    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
    if (!result)
    {
        return NULL;
    }

    asig_linseg_restart(&self->dsp);

    return result;
}

static PyObject *Linseg_stop(Linseg *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Stop(&self->dsp.base, args, kwds);
    if (result)
    {
        asig_linseg_prepare_stop(&self->dsp);
    }

    return result;
}

static PyObject *Linseg_multiply(Linseg *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Linseg_inplace_multiply(Linseg *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Linseg_add(Linseg *self, PyObject *arg)
{
    ADD
}

static PyObject *Linseg_inplace_add(Linseg *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Linseg_sub(Linseg *self, PyObject *arg)
{
    SUB
}

static PyObject *Linseg_inplace_sub(Linseg *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Linseg_div(Linseg *self, PyObject *arg)
{
    DIV
}

static PyObject *Linseg_inplace_div(Linseg *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Linseg_getMulAttribute(Linseg *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Linseg_setMulAttribute(Linseg *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Linseg_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Linseg_getAddAttribute(Linseg *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Linseg_setAddAttribute(Linseg *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Linseg_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Linseg_setList(Linseg *self, PyObject *value)
{
    if (Linseg_preparePoints(self, value) < 0)
    {
        return NULL;
    }

    Py_SETREF(self->pointslist, Py_NewRef(value));

    Py_RETURN_NONE;
}

static PyObject *Linseg_getPointsAttribute(Linseg *self, void *closure)
{
    return Py_NewRef(self->pointslist);
}

static int Linseg_setPointsAttribute(Linseg *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete pointslist.");

        return -1;
    }

    PyObject *result = Linseg_setList(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Linseg_pause(Linseg *self)
{
    asig_linseg_pause(&self->dsp);

    Py_RETURN_NONE;
}

static PyObject *Linseg_clear_data(Linseg *self)
{
    asig_linseg_clear(&self->dsp);

    Py_RETURN_NONE;
}

static PyObject *Linseg_setLoop(Linseg *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (!PyErr_Occurred() && (value < INT_MIN || value > INT_MAX))
    {
        PyErr_SetString(PyExc_OverflowError, "Envelope mode does not fit a C integer.");
    }

    if (PyErr_Occurred() || fader_status(asig_linseg_set_loop(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Native-backed arithmetic and retained list/completion properties. */
static PyGetSetDef Linseg_getset[] =
{
    {"pointslist", (getter)Linseg_getPointsAttribute, (setter)Linseg_setPointsAttribute, NULL, NULL},

    {"mul", (getter)Linseg_getMulAttribute, (setter)Linseg_setMulAttribute, NULL, NULL},
    {"add", (getter)Linseg_getAddAttribute, (setter)Linseg_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Envelope PyMemberDef declarations. */
static PyMemberDef Linseg_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Linseg, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Linseg, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Envelope PyMethodDef declarations. */
static PyMethodDef Linseg_methods[] =
{
    {"getServer", (PyCFunction)Linseg_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Linseg_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Linseg_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Linseg_stop, METH_VARARGS | METH_KEYWORDS, "Starts fadeout and stops computing."},
    {"clear", (PyCFunction)Linseg_clear_data, METH_NOARGS, "Resets the data buffer to 0."},
    {"pause", (PyCFunction)Linseg_pause, METH_NOARGS, "Toggles between play and stop without reset."},
    {"setList", (PyCFunction)Linseg_setList, METH_O, "Sets target points list."},
    {"setLoop", (PyCFunction)Linseg_setLoop, METH_O, "Sets looping mode."},
    {"setMul", (PyCFunction)Linseg_setMul, METH_O, "Sets Linseg mul factor."},
    {"setAdd", (PyCFunction)Linseg_setAdd, METH_O, "Sets Linseg add factor."},
    {"setSub", (PyCFunction)Linseg_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Linseg_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Envelope PyType_Slot declarations. */
static PyType_Slot LinsegType_slots[] =
{
    {Py_tp_dealloc, Linseg_dealloc},
    {Py_tp_doc, "Linseg objects. Generates a linear segments break-points line."},
    {Py_tp_traverse, Linseg_traverse},
    {Py_tp_clear, Linseg_clear},
    {Py_tp_methods, Linseg_methods},
    {Py_tp_members, Linseg_members},
    {Py_tp_getset, Linseg_getset},
    {Py_nb_add, Linseg_add},
    {Py_nb_subtract, Linseg_sub},
    {Py_nb_multiply, Linseg_multiply},
    {Py_nb_true_divide, Linseg_div},
    {Py_nb_inplace_add, Linseg_inplace_add},
    {Py_nb_inplace_subtract, Linseg_inplace_sub},
    {Py_nb_inplace_multiply, Linseg_inplace_multiply},
    {Py_nb_inplace_true_divide, Linseg_inplace_div},
    {Py_tp_new, Linseg_new},
    {0, NULL}
};

/* Envelope PyType_Spec declarations. */
static PyType_Spec LinsegType_spec =
{
    "_pyo.Linseg_base",
    sizeof(Linseg),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    LinsegType_slots
};

PyTypeObject *PyoCreateLinsegType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &LinsegType_spec, NULL);
}

/* Python source references and owned native expseg processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *pointslist;
    asig_expseg dsp;
} Expseg;

/* Prepare replacement storage transactionally, retaining active numerical history. */
static int Expseg_preparePoints(Expseg *self, PyObject *value)
{
    int count;
    double *points = fader_points(value, &count);
    if (!points)
    {
        return -1;
    }

    asig_status status = asig_expseg_set_points(&self->dsp, points, points + count, count);
    PyMem_RawFree(points);

    return fader_status(status);
}

static void Expseg_compute_next_data_frame(Expseg *self)
{
    asig_expseg_process(&self->dsp);
}

static int Expseg_traverse(Expseg *self, visitproc visit, void *arg)
{
    Py_VISIT(self->pointslist);
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Expseg_clear(Expseg *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_expseg_destroy(&self->dsp);
    Py_CLEAR(self->pointslist);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);

    return 0;
}

static void Expseg_dealloc(Expseg *self)
{
    pyo_GC_UNTRACK(self);
    Expseg_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Expseg_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *pointslist;
    int loop = 0;
    int init_to_first_value = 0;
    double exponent = 10;
    int inverse = 1;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"list", "loop", "exp", "inverse", "initToFirstVal", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|idiiOO",
        keywords,
        &pointslist,
        &loop,
        &exponent,
        &inverse,
        &init_to_first_value,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Expseg *self = (Expseg *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    int count;
    double *points = fader_points(pointslist, &count);
    if (!points)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_expseg_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        points,
        points + count,
        count,
        loop,
        init_to_first_value,
        NULL
    );
    PyMem_RawFree(points);
    if (fader_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->pointslist = Py_NewRef(pointslist);
    asig_expseg_set_exp(&self->dsp, exponent);
    asig_expseg_set_inverse(&self->dsp, inverse);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Expseg_compute_next_data_frame));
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

static PyObject *Expseg_getServer(Expseg *self)
{
    GET_SERVER
}

static PyObject *Expseg_getStream(Expseg *self)
{
    GET_STREAM
}

static PyObject *Expseg_setMul(Expseg *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Expseg_setAdd(Expseg *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Expseg_setSub(Expseg *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Expseg_setDiv(Expseg *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Expseg_play(Expseg *self, PyObject *args, PyObject *kwds)
{
    if (self->dsp.new_list && Expseg_preparePoints(self, self->pointslist) < 0)
    {
        return NULL;
    }

    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
    if (!result)
    {
        return NULL;
    }

    asig_expseg_restart(&self->dsp);

    return result;
}

static PyObject *Expseg_stop(Expseg *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Stop(&self->dsp.base, args, kwds);
    if (result)
    {
        asig_expseg_prepare_stop(&self->dsp);
    }

    return result;
}

static PyObject *Expseg_multiply(Expseg *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Expseg_inplace_multiply(Expseg *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Expseg_add(Expseg *self, PyObject *arg)
{
    ADD
}

static PyObject *Expseg_inplace_add(Expseg *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Expseg_sub(Expseg *self, PyObject *arg)
{
    SUB
}

static PyObject *Expseg_inplace_sub(Expseg *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Expseg_div(Expseg *self, PyObject *arg)
{
    DIV
}

static PyObject *Expseg_inplace_div(Expseg *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Expseg_getMulAttribute(Expseg *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Expseg_setMulAttribute(Expseg *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Expseg_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Expseg_getAddAttribute(Expseg *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Expseg_setAddAttribute(Expseg *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Expseg_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Expseg_setList(Expseg *self, PyObject *value)
{
    if (Expseg_preparePoints(self, value) < 0)
    {
        return NULL;
    }

    Py_SETREF(self->pointslist, Py_NewRef(value));

    Py_RETURN_NONE;
}

static PyObject *Expseg_getPointsAttribute(Expseg *self, void *closure)
{
    return Py_NewRef(self->pointslist);
}

static int Expseg_setPointsAttribute(Expseg *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete pointslist.");

        return -1;
    }

    PyObject *result = Expseg_setList(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Expseg_pause(Expseg *self)
{
    asig_expseg_pause(&self->dsp);

    Py_RETURN_NONE;
}

static PyObject *Expseg_clear_data(Expseg *self)
{
    asig_expseg_clear(&self->dsp);

    Py_RETURN_NONE;
}

static PyObject *Expseg_setLoop(Expseg *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (!PyErr_Occurred() && (value < INT_MIN || value > INT_MAX))
    {
        PyErr_SetString(PyExc_OverflowError, "Envelope mode does not fit a C integer.");
    }

    if (PyErr_Occurred() || fader_status(asig_expseg_set_loop(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Expseg_setExp(Expseg *self, PyObject *arg)
{
    if (!PyNumber_Check(arg))
    {
        Py_RETURN_NONE;
    }

    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || fader_status(asig_expseg_set_exp(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Expseg_setInverse(Expseg *self, PyObject *arg)
{
    if (!PyNumber_Check(arg))
    {
        Py_RETURN_NONE;
    }

    PyObject *integer = PyNumber_Long(arg);
    if (!integer)
    {
        return NULL;
    }

    long value = PyLong_AsLong(integer);
    Py_DECREF(integer);
    if (!PyErr_Occurred() && (value < INT_MIN || value > INT_MAX))
    {
        PyErr_SetString(PyExc_OverflowError, "Envelope mode does not fit a C integer.");
    }

    if (PyErr_Occurred() || fader_status(asig_expseg_set_inverse(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Native-backed arithmetic and retained list/completion properties. */
static PyGetSetDef Expseg_getset[] =
{
    {"pointslist", (getter)Expseg_getPointsAttribute, (setter)Expseg_setPointsAttribute, NULL, NULL},

    {"mul", (getter)Expseg_getMulAttribute, (setter)Expseg_setMulAttribute, NULL, NULL},
    {"add", (getter)Expseg_getAddAttribute, (setter)Expseg_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Envelope PyMemberDef declarations. */
static PyMemberDef Expseg_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Expseg, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Expseg, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Envelope PyMethodDef declarations. */
static PyMethodDef Expseg_methods[] =
{
    {"getServer", (PyCFunction)Expseg_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Expseg_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Expseg_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Expseg_stop, METH_VARARGS | METH_KEYWORDS, "Starts fadeout and stops computing."},
    {"pause", (PyCFunction)Expseg_pause, METH_NOARGS, "Toggles between play and stop without reset."},
    {"setList", (PyCFunction)Expseg_setList, METH_O, "Sets target points list."},
    {"setLoop", (PyCFunction)Expseg_setLoop, METH_O, "Sets looping mode."},
    {"setExp", (PyCFunction)Expseg_setExp, METH_O, "Sets exponent factor."},
    {"setInverse", (PyCFunction)Expseg_setInverse, METH_O, "Sets inverse factor."},
    {"clear", (PyCFunction)Expseg_clear_data, METH_NOARGS, "Resets the data buffer to 0."},
    {"setMul", (PyCFunction)Expseg_setMul, METH_O, "Sets Expseg mul factor."},
    {"setAdd", (PyCFunction)Expseg_setAdd, METH_O, "Sets Expseg add factor."},
    {"setSub", (PyCFunction)Expseg_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Expseg_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Envelope PyType_Slot declarations. */
static PyType_Slot ExpsegType_slots[] =
{
    {Py_tp_dealloc, Expseg_dealloc},
    {Py_tp_doc, "Expseg objects. Generates a linear segments break-points line."},
    {Py_tp_traverse, Expseg_traverse},
    {Py_tp_clear, Expseg_clear},
    {Py_tp_methods, Expseg_methods},
    {Py_tp_members, Expseg_members},
    {Py_tp_getset, Expseg_getset},
    {Py_nb_add, Expseg_add},
    {Py_nb_subtract, Expseg_sub},
    {Py_nb_multiply, Expseg_multiply},
    {Py_nb_true_divide, Expseg_div},
    {Py_nb_inplace_add, Expseg_inplace_add},
    {Py_nb_inplace_subtract, Expseg_inplace_sub},
    {Py_nb_inplace_multiply, Expseg_inplace_multiply},
    {Py_nb_inplace_true_divide, Expseg_inplace_div},
    {Py_tp_new, Expseg_new},
    {0, NULL}
};

/* Envelope PyType_Spec declarations. */
static PyType_Spec ExpsegType_spec =
{
    "_pyo.Expseg_base",
    sizeof(Expseg),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    ExpsegType_slots
};

PyTypeObject *PyoCreateExpsegType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ExpsegType_spec, NULL);
}
