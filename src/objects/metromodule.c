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

#include <limits.h>

/****************/
/**** Metro *****/
/****************/
/* Translate native construction errors at the Python boundary. */
static int trigger_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid trigger configuration or connection.");
    }

    return -1;
}

/* Python references and concrete native Metro state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter time;
    asig_metro dsp;
} Metro;

static void Metro_compute_next_data_frame(Metro *self)
{
    asig_metro_process(&self->dsp);
}

static int Metro_traverse(Metro *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->time.object);
    Py_VISIT(self->time.stream);
    return 0;
}

static int Metro_clear(Metro *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_metro_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->time.object);
    Py_CLEAR(self->time.stream);
    Py_CLEAR(self->server);
    return 0;
}

static void Metro_dealloc(Metro *self)
{
    pyo_GC_UNTRACK(self);
    Metro_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Metro_getServer(Metro *self)
{
    Py_INCREF(self->server);
    return self->server;
}

static PyObject *Metro_getStream(Metro *self)
{
    Py_INCREF(self->stream);
    return (PyObject *)self->stream;
}

static PyObject *Metro_play(Metro *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Metro_stop(Metro *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Stop(&self->dsp.base, args, kwds);
    return result;
}

static PyObject *Metro_setMul(Metro *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Metro_setAdd(Metro *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Metro_setSub(Metro *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Metro_setDiv(Metro *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Metro_multiply(Metro *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Metro_add(Metro *self, PyObject *arg)
{
    ADD
}

static PyObject *Metro_sub(Metro *self, PyObject *arg)
{
    SUB
}

static PyObject *Metro_div(Metro *self, PyObject *arg)
{
    DIV
}

static PyObject *Metro_inplace_multiply(Metro *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Metro_inplace_add(Metro *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Metro_inplace_sub(Metro *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Metro_inplace_div(Metro *self, PyObject *arg)
{
    INPLACE_DIV
}

/* Validated bindings commit source references after native connection updates. */
static void Metro_apply_time(void *object, double value, const asig_stream *source)
{
    asig_metro *self = object;
    if (source)
    {
        asig_metro_set_time_stream(self, source);
    }
    else
    {
        asig_metro_set_time(self, value);
    }
}

static PyObject *Metro_setTime(Metro *self, PyObject *arg)
{
    if (arg && PyNumber_Check(arg))
    {
        double value = PyFloat_AsDouble(arg);
        if (PyErr_Occurred())
        {
            return NULL;
        }

        if (!isfinite(value) || value <= 0)
        {
            PyErr_SetString(PyExc_ValueError, "Invalid time in seconds.");
            return NULL;
        }
    }

    return Asig_SetParameter(arg, &self->time, Metro_apply_time, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Metro_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *time = NULL;
    double offset = 0;
    static char *keywords[] = {"time", "offset", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "|Od", keywords, &time, &offset))
    {
        return NULL;
    }

    Metro *self = (Metro *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (trigger_error(asig_metro_init_from_server(&self->dsp, &((Server *)self->server)->dsp, offset, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_bindCore(self->stream, &self->dsp.base.stream);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Metro_compute_next_data_frame));
    if (time)
    {
        PyObject *result = Metro_setTime(self, time);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    return (PyObject *)self;
}

static PyObject *Metro_get_time(Metro *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->time, self->dsp.time);
}

static int Metro_set_time(Metro *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger parameters.");
        return -1;
    }

    PyObject *result = Metro_setTime(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Metro_get_mul(Metro *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Metro_set_mul(Metro *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger parameters.");
        return -1;
    }

    PyObject *result = Metro_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *Metro_get_add(Metro *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Metro_set_add(Metro *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger parameters.");
        return -1;
    }

    PyObject *result = Metro_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

/* Native-backed parameter descriptors. */
static PyGetSetDef Metro_getset[] =
{
    {"time", (getter)Metro_get_time, (setter)Metro_set_time, "time parameter.", NULL},
    {"mul", (getter)Metro_get_mul, (setter)Metro_set_mul, "mul parameter.", NULL},
    {"add", (getter)Metro_get_add, (setter)Metro_set_add, "add parameter.", NULL},
    {NULL}
};

/* Python lifetime references exposed for compatibility. */
static PyMemberDef Metro_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Metro, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Metro, stream), READONLY, "Scheduling stream."},
    {NULL}
};

/* Python methods for the concrete trigger adapter. */
static PyMethodDef Metro_methods[] =
{
    {"getServer", (PyCFunction)Metro_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Metro_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Metro_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Metro_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setTime", (PyCFunction)Metro_setTime, METH_O, "Sets time factor."},
    {"setMul", (PyCFunction)Metro_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Metro_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Metro_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Metro_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python type callbacks for the concrete trigger adapter. */
static PyType_Slot MetroType_slots[] = {
    {Py_tp_dealloc, Metro_dealloc},
    {Py_tp_doc, "Metro objects. Create a metronome."},
    {Py_tp_traverse, Metro_traverse},
    {Py_tp_clear, Metro_clear},
    {Py_tp_methods, Metro_methods},
    {Py_tp_members, Metro_members},
    {Py_tp_getset, Metro_getset},
    {Py_tp_new, Metro_new},
    {Py_nb_add, Metro_add},
    {Py_nb_subtract, Metro_sub},
    {Py_nb_multiply, Metro_multiply},
    {Py_nb_true_divide, Metro_div},
    {Py_nb_inplace_add, Metro_inplace_add},
    {Py_nb_inplace_subtract, Metro_inplace_sub},
    {Py_nb_inplace_multiply, Metro_inplace_multiply},
    {Py_nb_inplace_true_divide, Metro_inplace_div},
    {0, NULL}
};

/* Heap type definition for the concrete trigger adapter. */
static PyType_Spec MetroType_spec =
{
    "_pyo.Metro_base",
    sizeof(Metro),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MetroType_slots
};

PyTypeObject *
PyoCreateMetroType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MetroType_spec, NULL);
}


/* Parse bounded native integer settings without silent narrowing. */
static int metro_integer(PyObject *value, int *result)
{
    long number = PyLong_AsLong(value);
    if (PyErr_Occurred())
    {
        return -1;
    }

    if (number < INT_MIN || number > INT_MAX)
    {
        PyErr_SetString(PyExc_OverflowError, "Trigger setting does not fit a native integer.");

        return -1;
    }

    *result = (int)number;

    return 0;
}

/* Prepare immutable numerical sequence membership before a native cycle-boundary update. */
static double *metro_sequence(PyObject *sequence, size_t *count)
{
    if (!PyList_Check(sequence) || PyList_GET_SIZE(sequence) < 1 ||
        PyList_GET_SIZE(sequence) > INT_MAX || (size_t)PyList_GET_SIZE(sequence) > SIZE_MAX / sizeof(double))
    {
        PyErr_SetString(PyExc_ValueError, "Seq requires a nonempty duration list of representable size.");

        return NULL;
    }

    PyObject *snapshot = PyList_AsTuple(sequence);
    if (!snapshot)
    {
        return NULL;
    }

    *count = (size_t)PyTuple_GET_SIZE(snapshot);
    double *values = PyMem_Malloc(*count * sizeof(double));
    if (!values)
    {
        Py_DECREF(snapshot);
        PyErr_NoMemory();

        return NULL;
    }

    for (size_t i = 0; i < *count; i++)
    {
        values[i] = PyFloat_AsDouble(PyTuple_GET_ITEM(snapshot, i));
        if (PyErr_Occurred() || !isfinite(values[i]) || values[i] < 0)
        {
            PyMem_Free(values);
            Py_DECREF(snapshot);
            if (!PyErr_Occurred())
            {
                PyErr_SetString(PyExc_ValueError, "Sequence multipliers must be finite and nonnegative.");
            }

            return NULL;
        }
    }

    Py_DECREF(snapshot);

    return values;
}

/* Python ownership for the concrete Seqer native object. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PyObject *sequence;
    AsigParameter time;
    AsigParameter speed;
    asig_seqer dsp;
} Seqer;

static void Seqer_compute_next_data_frame(Seqer *self)
{
    asig_seqer_process(&self->dsp);
}

static int Seqer_traverse(Seqer *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->sequence);
    Py_VISIT(self->time.object);
    Py_VISIT(self->time.stream);
    Py_VISIT(self->speed.object);
    Py_VISIT(self->speed.stream);

    return 0;
}

static int Seqer_clear(Seqer *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_seqer_destroy(&self->dsp);
    Asig_ClearParameter(&self->time);
    Asig_ClearParameter(&self->speed);
    Py_CLEAR(self->sequence);
    Py_CLEAR(self->server);

    return 0;
}

static void Seqer_dealloc(Seqer *self)
{
    pyo_GC_UNTRACK(self);
    Seqer_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Seqer_getServer(Seqer *self)
{
    GET_SERVER
}

static PyObject *Seqer_getStream(Seqer *self)
{
    GET_STREAM
}

static void Seqer_apply_time(void *context, double value, const asig_stream *source)
{
    trigger_error(asig_seqer_set_time(context, value, source));
}

static PyObject *Seqer_setTime(Seqer *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->time, Seqer_apply_time, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Seqer_get_time(Seqer *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->time, self->dsp.time);
}

static int Seqer_set_time(Seqer *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger controls.");

        return -1;
    }

    PyObject *result = Seqer_setTime(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Seqer_apply_speed(void *context, double value, const asig_stream *source)
{
    trigger_error(asig_seqer_set_speed(context, value, source));
}

static PyObject *Seqer_setSpeed(Seqer *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->speed, Seqer_apply_speed, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Seqer_get_speed(Seqer *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->speed, self->dsp.speed);
}

static int Seqer_set_speed(Seqer *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger controls.");

        return -1;
    }

    PyObject *result = Seqer_setSpeed(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Seqer_play(Seqer *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );
    if (result)
    {
        asig_seqer_reset(&self->dsp);
    }

    return result;
}

static PyObject *Seqer_stop(Seqer *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *Seqer_setSeq(Seqer *self, PyObject *arg)
{
    size_t count;
    double *values = metro_sequence(arg, &count);
    if (!values)
    {
        return NULL;
    }

    asig_status status = asig_seqer_set_seq(&self->dsp, values, count);
    PyMem_Free(values);
    if (trigger_error(status) < 0)
    {
        return NULL;
    }

    Py_XSETREF(self->sequence, Py_NewRef(arg));
    Py_RETURN_NONE;
}

static PyObject *Seqer_setOnlyonce(Seqer *self, PyObject *arg)
{
    int value;
    if (metro_integer(arg, &value) < 0)
    {
        return NULL;
    }

    asig_seqer_set_onlyonce(&self->dsp, value);
    Py_RETURN_NONE;
}

static PyObject *Seqer_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *time = NULL, *sequence = NULL, *speed = NULL;
    int poly = 1, onlyonce = 0;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"time", "seq", "poly", "onlyonce", "speed", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "|OOiiO", keywords, &time, &sequence, &poly, &onlyonce, &speed))
    {
        return NULL;
    }

    Seqer *self = (Seqer *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (!sequence)
    {
        self->sequence = Py_BuildValue("[d]", 1.);
    }
    else
    {
        self->sequence = Py_NewRef(sequence);
    }

    if (!self->sequence)
    {
        Py_DECREF(self);

        return NULL;
    }

    size_t count;
    double *values = metro_sequence(self->sequence, &count);
    if (!values)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_seqer_init_from_server(&self->dsp, server, poly, values, count, NULL);
    PyMem_Free(values);
    if (trigger_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    if (time)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setTime", time);
    }

    if (speed)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setSpeed", speed);
    }

    asig_seqer_set_onlyonce(&self->dsp, onlyonce);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Seqer_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed controls. */
static PyGetSetDef Seqer_getset[] = {
    {"time", (getter)Seqer_get_time, (setter)Seqer_set_time, NULL, NULL},
    {"speed", (getter)Seqer_get_speed, (setter)Seqer_set_speed, NULL, NULL},
    {NULL}
};

/* Immutable server and stream identities. */
static PyMemberDef Seqer_members[] = {
    {"server", T_OBJECT_EX, offsetof(Seqer, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Seqer, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling and control methods. */
static PyMethodDef Seqer_methods[] =
{
    {"getServer", (PyCFunction)Seqer_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Seqer_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Seqer_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Seqer_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setTime", (PyCFunction)Seqer_setTime, METH_O, "Sets time factor."},
    {"setSpeed", (PyCFunction)Seqer_setSpeed, METH_O, "Sets speed factor."},
    {"setSeq", (PyCFunction)Seqer_setSeq, METH_O, "Sets duration sequence."},
    {"setOnlyonce", (PyCFunction)Seqer_setOnlyonce, METH_O, "Sets onlyonce attribute."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, numeric slots and properties. */
static PyType_Slot SeqerType_slots[] = {
    {Py_tp_dealloc, Seqer_dealloc},
    {Py_tp_doc, "Seqer objects. Creates a metronome with a duration sequence."},
    {Py_tp_traverse, Seqer_traverse},
    {Py_tp_clear, Seqer_clear},
    {Py_tp_methods, Seqer_methods},
    {Py_tp_members, Seqer_members},
    {Py_tp_getset, Seqer_getset},
    {Py_tp_new, Seqer_new},
    {0, NULL}
};

/* Public extension identity. */
static PyType_Spec SeqerType_spec =
{
    "_pyo.Seqer_base",
    sizeof(Seqer),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    SeqerType_slots
};

PyTypeObject *PyoCreateSeqerType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SeqerType_spec, NULL);
}

/* Python ownership for the concrete Clouder native object. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter density;
    asig_clouder dsp;
} Clouder;

static void Clouder_compute_next_data_frame(Clouder *self)
{
    asig_clouder_process(&self->dsp);
}

static int Clouder_traverse(Clouder *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->density.object);
    Py_VISIT(self->density.stream);

    return 0;
}

static int Clouder_clear(Clouder *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_clouder_destroy(&self->dsp);
    Asig_ClearParameter(&self->density);
    Py_CLEAR(self->server);

    return 0;
}

static void Clouder_dealloc(Clouder *self)
{
    pyo_GC_UNTRACK(self);
    Clouder_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Clouder_getServer(Clouder *self)
{
    GET_SERVER
}

static PyObject *Clouder_getStream(Clouder *self)
{
    GET_STREAM
}

static void Clouder_apply_density(void *context, double value, const asig_stream *source)
{
    trigger_error(asig_clouder_set_density(context, value, source));
}

static PyObject *Clouder_setDensity(Clouder *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->density, Clouder_apply_density, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Clouder_get_density(Clouder *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->density, self->dsp.density);
}

static int Clouder_set_density(Clouder *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger controls.");

        return -1;
    }

    PyObject *result = Clouder_setDensity(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Clouder_play(Clouder *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );

    return result;
}

static PyObject *Clouder_stop(Clouder *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *Clouder_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *density = NULL;
    int poly = 1;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"density", "poly", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "|Oi", keywords, &density, &poly))
    {
        return NULL;
    }

    Clouder *self = (Clouder *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    asig_status status = asig_clouder_init_from_server(&self->dsp, server, poly, NULL, NULL);
    if (trigger_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    if (density)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDensity", density);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Clouder_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    PyoModuleState *state = PyoState_Get();
    if (!state || Server_generateSeed((Server *)self->server, CLOUD_ID) < 0)
    {
        PyErr_SetString(PyExc_RuntimeError, "Cannot initialize trigger random state.");
        Py_DECREF(self);

        return NULL;
    }

    asig_clouder_set_random_state(&self->dsp, &state->rand_seed);

    return (PyObject *)self;
}

/* Checked native-backed controls. */
static PyGetSetDef Clouder_getset[] = {
    {"density", (getter)Clouder_get_density, (setter)Clouder_set_density, NULL, NULL},
    {NULL}
};

/* Immutable server and stream identities. */
static PyMemberDef Clouder_members[] = {
    {"server", T_OBJECT_EX, offsetof(Clouder, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Clouder, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling and control methods. */
static PyMethodDef Clouder_methods[] =
{
    {"getServer", (PyCFunction)Clouder_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Clouder_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Clouder_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Clouder_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setDensity", (PyCFunction)Clouder_setDensity, METH_O, "Sets density factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, numeric slots and properties. */
static PyType_Slot ClouderType_slots[] = {
    {Py_tp_dealloc, Clouder_dealloc},
    {Py_tp_doc, "Clouder objects. Create a cloud of triggers."},
    {Py_tp_traverse, Clouder_traverse},
    {Py_tp_clear, Clouder_clear},
    {Py_tp_methods, Clouder_methods},
    {Py_tp_members, Clouder_members},
    {Py_tp_getset, Clouder_getset},
    {Py_tp_new, Clouder_new},
    {0, NULL}
};

/* Public extension identity. */
static PyType_Spec ClouderType_spec =
{
    "_pyo.Clouder_base",
    sizeof(Clouder),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    ClouderType_slots
};

PyTypeObject *PyoCreateClouderType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ClouderType_spec, NULL);
}

/* Python ownership for the concrete Beater native object. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter time;
    asig_beater dsp;
} Beater;

static void Beater_compute_next_data_frame(Beater *self)
{
    asig_beater_process(&self->dsp);
}

static int Beater_traverse(Beater *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->time.object);
    Py_VISIT(self->time.stream);

    return 0;
}

static int Beater_clear(Beater *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_beater_destroy(&self->dsp);
    Asig_ClearParameter(&self->time);
    Py_CLEAR(self->server);

    return 0;
}

static void Beater_dealloc(Beater *self)
{
    pyo_GC_UNTRACK(self);
    Beater_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Beater_getServer(Beater *self)
{
    GET_SERVER
}

static PyObject *Beater_getStream(Beater *self)
{
    GET_STREAM
}

static void Beater_apply_time(void *context, double value, const asig_stream *source)
{
    trigger_error(asig_beater_set_time(context, value, source));
}

static PyObject *Beater_setTime(Beater *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->time, Beater_apply_time, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Beater_get_time(Beater *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->time, self->dsp.time);
}

static int Beater_set_time(Beater *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger controls.");

        return -1;
    }

    PyObject *result = Beater_setTime(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Beater_play(Beater *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );
    if (result)
    {
        asig_beater_restart(&self->dsp);
    }

    return result;
}

static PyObject *Beater_stop(Beater *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *Beater_setOnlyonce(Beater *self, PyObject *arg)
{
    int value;
    if (metro_integer(arg, &value) < 0)
    {
        return NULL;
    }

    asig_beater_set_onlyonce(&self->dsp, value);
    Py_RETURN_NONE;
}

static PyObject *Beater_reset(Beater *self)
{
    asig_beater_reset(&self->dsp);
    Py_RETURN_NONE;
}

static PyObject *Beater_setTaps(Beater *self, PyObject *arg)
{
    int taps;
    if (metro_integer(arg, &taps) < 0 || trigger_error(asig_beater_set_taps(&self->dsp, taps)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Beater_setWeights(Beater *self, PyObject *args, PyObject *kwds)
{
    PyObject *first = NULL, *second = NULL, *third = NULL;
    int weight1 = self->dsp.weight1, weight2 = self->dsp.weight2, weight3 = self->dsp.weight3;
    /* Optional probability threshold keywords. */
    static char *keywords[] = {"weight1", "weight2", "weight3", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "|OOO", keywords, &first, &second, &third) ||
        (first && metro_integer(first, &weight1) < 0) ||
        (second && metro_integer(second, &weight2) < 0) ||
        (third && metro_integer(third, &weight3) < 0) ||
        trigger_error(asig_beater_set_weights(&self->dsp, weight1, weight2, weight3)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Beater_newPattern(Beater *self, PyObject *arg)
{
    int now;
    if (metro_integer(arg, &now) < 0 || trigger_error(asig_beater_new_pattern(&self->dsp, now)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Beater_fillPattern(Beater *self)
{
    if (trigger_error(asig_beater_fill(&self->dsp)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Beater_storePreset(Beater *self, PyObject *arg)
{
    int index;
    if (metro_integer(arg, &index) < 0)
    {
        return NULL;
    }

    if (index < 0 || index > 31)
    {
        PyErr_SetString(PyExc_IndexError, "Beat preset index must be between 0 and 31.");

        return NULL;
    }

    if (trigger_error(asig_beater_store(&self->dsp, index)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Beater_recallPreset(Beater *self, PyObject *arg)
{
    int index;
    if (metro_integer(arg, &index) < 0)
    {
        return NULL;
    }

    if (index < 0 || index > 31)
    {
        PyErr_SetString(PyExc_IndexError, "Beat preset index must be between 0 and 31.");

        return NULL;
    }

    if (trigger_error(asig_beater_recall(&self->dsp, index)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Beater_getPresets(Beater *self)
{
    PyObject *presets = PyList_New(0);
    if (!presets)
    {
        return NULL;
    }

    for (int slot = 0; slot < 32; slot++)
    {
        int count = self->dsp.preset[slot][0];
        if (!count)
        {
            continue;
        }

        PyObject *row = PyList_New(count + 1);
        if (!row)
        {
            Py_DECREF(presets);

            return NULL;
        }

        for (int i = 0; i <= count; i++)
        {
            PyObject *value = PyLong_FromLong(self->dsp.preset[slot][i]);
            if (!value)
            {
                Py_DECREF(row);
                Py_DECREF(presets);

                return NULL;
            }

            PyList_SET_ITEM(row, i, value);
        }

        int status = PyList_Append(presets, row);
        Py_DECREF(row);
        if (status < 0)
        {
            Py_DECREF(presets);

            return NULL;
        }
    }

    return presets;
}

static PyObject *Beater_setPresets(Beater *self, PyObject *arg)
{
    if (!PyList_Check(arg))
    {
        PyErr_SetString(PyExc_TypeError, "Beat presets must be a list.");

        return NULL;
    }

    Py_ssize_t count = PyList_GET_SIZE(arg);
    if (count > 32)
    {
        PyErr_SetString(PyExc_ValueError, "Beat accepts at most 32 presets.");

        return NULL;
    }

    int presets[32][65] = {{0}};
    for (Py_ssize_t slot = 0; slot < count; slot++)
    {
        PyObject *row = PyList_GET_ITEM(arg, slot);
        if (!PyList_Check(row) || PyList_GET_SIZE(row) < 1)
        {
            PyErr_SetString(PyExc_ValueError, "A preset requires a tap count and values.");

            return NULL;
        }

        int taps;
        if (metro_integer(PyList_GET_ITEM(row, 0), &taps) < 0)
        {
            return NULL;
        }

        if (taps < 1 || taps > 64 || PyList_GET_SIZE(row) < taps + 1)
        {
            PyErr_SetString(PyExc_ValueError, "Beat preset taps must be 1..64 with enough values.");

            return NULL;
        }

        presets[slot][0] = taps;
        for (int i = 0; i < taps; i++)
        {
            if (metro_integer(PyList_GET_ITEM(row, i + 1), &presets[slot][i + 1]) < 0)
            {
                return NULL;
            }
        }
    }

    if (trigger_error(asig_beater_set_presets(&self->dsp, (const int (*)[65])presets, (size_t)count)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Beater_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *time = NULL;
    int taps = 16, weight1 = 80, weight2 = 50, weight3 = 30, poly = 1, onlyonce = 0;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"time", "taps", "weight1", "weight2", "weight3", "poly", "onlyonce", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "|Oiiiiii",
        keywords,
        &time,
        &taps,
        &weight1,
        &weight2,
        &weight3,
        &poly,
        &onlyonce
    ))
    {
        return NULL;
    }

    Beater *self = (Beater *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    asig_status status = asig_beater_init_from_server(
        &self->dsp,
        server,
        poly,
        taps,
        weight1,
        weight2,
        weight3,
        NULL,
        NULL
    );
    if (trigger_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    if (time)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setTime", time);
    }

    asig_beater_set_onlyonce(&self->dsp, onlyonce);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Beater_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    PyoModuleState *state = PyoState_Get();
    if (!state || Server_generateSeed((Server *)self->server, BEATER_ID) < 0)
    {
        PyErr_SetString(PyExc_RuntimeError, "Cannot initialize trigger random state.");
        Py_DECREF(self);

        return NULL;
    }

    asig_beater_set_random_state(&self->dsp, &state->rand_seed);

    return (PyObject *)self;
}

/* Checked native-backed controls. */
static PyGetSetDef Beater_getset[] = {
    {"time", (getter)Beater_get_time, (setter)Beater_set_time, NULL, NULL},
    {NULL}
};

/* Immutable server and stream identities. */
static PyMemberDef Beater_members[] = {
    {"server", T_OBJECT_EX, offsetof(Beater, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Beater, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling and control methods. */
static PyMethodDef Beater_methods[] =
{
    {"getServer", (PyCFunction)Beater_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Beater_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Beater_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Beater_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setTime", (PyCFunction)Beater_setTime, METH_O, "Sets tap duration."},
    {"setTaps", (PyCFunction)Beater_setTaps, METH_O, "Sets number of taps in the pattern."},
    {"setWeights", (PyCFunction)Beater_setWeights, METH_VARARGS | METH_KEYWORDS, "Sets probabilities for time accents in the pattern."},
    {"new", (PyCFunction)Beater_newPattern, METH_O, "Generates a new pattern."},
    {"fill", (PyCFunction)Beater_fillPattern, METH_NOARGS, "Generates a fillin pattern and then restore the current pattern."},
    {"store", (PyCFunction)Beater_storePreset, METH_O, "Store the current pattern in a memory slot."},
    {"recall", (PyCFunction)Beater_recallPreset, METH_O, "Recall a pattern previously stored in a memory slot."},
    {"getPresets", (PyCFunction)Beater_getPresets, METH_NOARGS, "Returns the list of stored presets."},
    {"setPresets", (PyCFunction)Beater_setPresets, METH_O, "Store a list of presets."},
    {"setOnlyonce", (PyCFunction)Beater_setOnlyonce, METH_O, "Sets onlyonce attribute."},
    {"reset", (PyCFunction)Beater_reset, METH_NOARGS, "Resets counters to 0."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, numeric slots and properties. */
static PyType_Slot BeaterType_slots[] = {
    {Py_tp_dealloc, Beater_dealloc},
    {Py_tp_doc, "Beater objects. Create an algorithmic beat sequence."},
    {Py_tp_traverse, Beater_traverse},
    {Py_tp_clear, Beater_clear},
    {Py_tp_methods, Beater_methods},
    {Py_tp_members, Beater_members},
    {Py_tp_getset, Beater_getset},
    {Py_tp_new, Beater_new},
    {0, NULL}
};

/* Public extension identity. */
static PyType_Spec BeaterType_spec =
{
    "_pyo.Beater_base",
    sizeof(Beater),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    BeaterType_slots
};

PyTypeObject *PyoCreateBeaterType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &BeaterType_spec, NULL);
}

/* Python ownership for the concrete TrigBurster native object. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PyObject *input;
    Stream *input_stream;
    asig_trig_burster dsp;
} TrigBurster;

static void TrigBurster_compute_next_data_frame(TrigBurster *self)
{
    asig_trig_burster_process(&self->dsp);
}

static int TrigBurster_traverse(TrigBurster *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);

    return 0;
}

static int TrigBurster_clear(TrigBurster *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_trig_burster_destroy(&self->dsp);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Py_CLEAR(self->server);

    return 0;
}

static void TrigBurster_dealloc(TrigBurster *self)
{
    pyo_GC_UNTRACK(self);
    TrigBurster_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *TrigBurster_getServer(TrigBurster *self)
{
    GET_SERVER
}

static PyObject *TrigBurster_getStream(TrigBurster *self)
{
    GET_STREAM
}

static PyObject *TrigBurster_play(TrigBurster *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );

    return result;
}

static PyObject *TrigBurster_stop(TrigBurster *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *TrigBurster_setTime(TrigBurster *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || trigger_error(asig_trig_burster_set_time(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *TrigBurster_setCount(TrigBurster *self, PyObject *arg)
{
    int value;
    if (metro_integer(arg, &value) < 0 || trigger_error(asig_trig_burster_set_count(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *TrigBurster_setExpand(TrigBurster *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || trigger_error(asig_trig_burster_set_expand(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *TrigBurster_setAmpfade(TrigBurster *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || trigger_error(asig_trig_burster_set_ampfade(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *TrigBurster_setInput(TrigBurster *self, PyObject *arg)
{
    Stream *source = Asig_GetStream(arg, self->dsp.base.bufsize);
    if (!source)
    {
        return NULL;
    }

    if (trigger_error(asig_trig_burster_set_input(&self->dsp, source->core)) < 0)
    {
        Py_DECREF(source);

        return NULL;
    }

    PyObject *previous_input = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(arg);
    self->input_stream = source;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);
    Py_RETURN_NONE;
}

static PyObject *TrigBurster_get_input(TrigBurster *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input);
}

static int TrigBurster_set_input(TrigBurster *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete the burst trigger connection.");

        return -1;
    }

    PyObject *result = TrigBurster_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TrigBurster_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    MYFLT time = .25, expand = 1, ampfade = 1;
    int count = 10, poly = 1;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"input", "time", "count", "expand", "ampfade", "poly", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        TYPE_O_FIFFI,
        keywords,
        &input,
        &time,
        &count,
        &expand,
        &ampfade,
        &poly
    ))
    {
        return NULL;
    }

    TrigBurster *self = (TrigBurster *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_stream = Asig_GetStream(input, asig_server_get_buffer_size(server));
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_trig_burster_init_from_server(
        &self->dsp,
        server,
        poly,
        self->input_stream->core,
        time,
        count,
        expand,
        ampfade,
        NULL
    );
    if (trigger_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TrigBurster_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    asig_stream_start(&self->dsp.base.stream, 0, 0, 0, 0);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed controls. */
static PyGetSetDef TrigBurster_getset[] = {
    {"input", (getter)TrigBurster_get_input, (setter)TrigBurster_set_input, NULL, NULL},
    {NULL}
};

/* Immutable server and stream identities. */
static PyMemberDef TrigBurster_members[] = {
    {"server", T_OBJECT_EX, offsetof(TrigBurster, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(TrigBurster, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling and control methods. */
static PyMethodDef TrigBurster_methods[] =
{
    {"getServer", (PyCFunction)TrigBurster_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TrigBurster_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)TrigBurster_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)TrigBurster_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setInput", (PyCFunction)TrigBurster_setInput, METH_O, "Replace the trigger source."},
    {"setTime", (PyCFunction)TrigBurster_setTime, METH_O, "Sets the base time of the serie."},
    {"setCount", (PyCFunction)TrigBurster_setCount, METH_O, "Sets the number of trigs in the serie."},
    {"setExpand", (PyCFunction)TrigBurster_setExpand, METH_O, "Sets the time's expansion factor of the serie."},
    {"setAmpfade", (PyCFunction)TrigBurster_setAmpfade, METH_O, "Sets the amplitude's expansion factor of the serie."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, numeric slots and properties. */
static PyType_Slot TrigBursterType_slots[] = {
    {Py_tp_dealloc, TrigBurster_dealloc},
    {Py_tp_doc, "TrigBurster objects. Create an algorithmic beat sequence."},
    {Py_tp_traverse, TrigBurster_traverse},
    {Py_tp_clear, TrigBurster_clear},
    {Py_tp_methods, TrigBurster_methods},
    {Py_tp_members, TrigBurster_members},
    {Py_tp_getset, TrigBurster_getset},
    {Py_tp_new, TrigBurster_new},
    {0, NULL}
};

/* Public extension identity. */
static PyType_Spec TrigBursterType_spec =
{
    "_pyo.TrigBurster_base",
    sizeof(TrigBurster),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TrigBursterType_slots
};

PyTypeObject *PyoCreateTrigBursterType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TrigBursterType_spec, NULL);
}

/* Python ownership for the concrete Trig native object. */
typedef struct
{
    asig_audio_HEAD
    asig_trig dsp;
} Trig;

static void Trig_compute_next_data_frame(Trig *self)
{
    asig_trig_process(&self->dsp);
}

static int Trig_traverse(Trig *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Trig_clear(Trig *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_trig_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Trig_dealloc(Trig *self)
{
    pyo_GC_UNTRACK(self);
    Trig_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Trig_getServer(Trig *self)
{
    GET_SERVER
}

static PyObject *Trig_getStream(Trig *self)
{
    GET_STREAM
}

static PyObject *Trig_setMul(Trig *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Trig_setAdd(Trig *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Trig_setDiv(Trig *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Trig_setSub(Trig *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Trig_multiply(Trig *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Trig_add(Trig *self, PyObject *arg)
{
    ADD
}

static PyObject *Trig_sub(Trig *self, PyObject *arg)
{
    SUB
}

static PyObject *Trig_div(Trig *self, PyObject *arg)
{
    DIV
}

static PyObject *Trig_inplace_multiply(Trig *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Trig_inplace_add(Trig *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Trig_inplace_sub(Trig *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Trig_inplace_div(Trig *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Trig_get_mul(Trig *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Trig_set_mul(Trig *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Trig_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Trig_get_add(Trig *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Trig_set_add(Trig *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Trig_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Trig_play(Trig *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
    if (result)
    {
        asig_trig_arm(&self->dsp);
    }

    return result;
}

static PyObject *Trig_stop(Trig *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Trig_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    /* Existing constructor keyword order. */
    static char *keywords[] = {NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "", keywords))
    {
        return NULL;
    }

    Trig *self = (Trig *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    asig_status status = asig_trig_init_from_server(&self->dsp, server, NULL);
    if (trigger_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Trig_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    asig_object_play(&self->dsp.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed controls. */
static PyGetSetDef Trig_getset[] = {
    {"mul", (getter)Trig_get_mul, (setter)Trig_set_mul, NULL, NULL},
    {"add", (getter)Trig_get_add, (setter)Trig_set_add, NULL, NULL},
    {NULL}
};

/* Immutable server and stream identities. */
static PyMemberDef Trig_members[] = {
    {"server", T_OBJECT_EX, offsetof(Trig, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Trig, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling and control methods. */
static PyMethodDef Trig_methods[] =
{
    {"getServer", (PyCFunction)Trig_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Trig_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Trig_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Trig_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)Trig_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Trig_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Trig_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Trig_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, numeric slots and properties. */
static PyType_Slot TrigType_slots[] = {
    {Py_tp_dealloc, Trig_dealloc},
    {Py_tp_doc, "Trig objects. Sends one trig."},
    {Py_tp_traverse, Trig_traverse},
    {Py_tp_clear, Trig_clear},
    {Py_tp_methods, Trig_methods},
    {Py_tp_members, Trig_members},
    {Py_tp_getset, Trig_getset},
    {Py_tp_new, Trig_new},
    {Py_nb_add, Trig_add},
    {Py_nb_subtract, Trig_sub},
    {Py_nb_multiply, Trig_multiply},
    {Py_nb_true_divide, Trig_div},
    {Py_nb_inplace_add, Trig_inplace_add},
    {Py_nb_inplace_subtract, Trig_inplace_sub},
    {Py_nb_inplace_multiply, Trig_inplace_multiply},
    {Py_nb_inplace_true_divide, Trig_inplace_div},
    {0, NULL}
};

/* Public extension identity. */
static PyType_Spec TrigType_spec =
{
    "_pyo.Trig_base",
    sizeof(Trig),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TrigType_slots
};

PyTypeObject *PyoCreateTrigType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TrigType_spec, NULL);
}

/* Python ownership for the concrete Seq native object. */
typedef struct
{
    asig_audio_HEAD
    PyObject *main_player;
    asig_seq dsp;
} Seq;

static void Seq_compute_next_data_frame(Seq *self)
{
    asig_seq_process(&self->dsp);
}

static int Seq_traverse(Seq *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->main_player);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Seq_clear(Seq *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_seq_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->main_player);
    Py_CLEAR(self->server);

    return 0;
}

static void Seq_dealloc(Seq *self)
{
    pyo_GC_UNTRACK(self);
    Seq_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Seq_getServer(Seq *self)
{
    GET_SERVER
}

static PyObject *Seq_getStream(Seq *self)
{
    GET_STREAM
}

static PyObject *Seq_setMul(Seq *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *Seq_setAdd(Seq *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *Seq_setDiv(Seq *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *Seq_setSub(Seq *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *Seq_multiply(Seq *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Seq_add(Seq *self, PyObject *arg)
{
    ADD
}

static PyObject *Seq_sub(Seq *self, PyObject *arg)
{
    SUB
}

static PyObject *Seq_div(Seq *self, PyObject *arg)
{
    DIV
}

static PyObject *Seq_inplace_multiply(Seq *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Seq_inplace_add(Seq *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Seq_inplace_sub(Seq *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Seq_inplace_div(Seq *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Seq_get_mul(Seq *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.output.base.mul);
}

static int Seq_set_mul(Seq *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Seq_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Seq_get_add(Seq *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.output.base.add);
}

static int Seq_set_add(Seq *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Seq_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Seq_play(Seq *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 0);

    return result;
}

static PyObject *Seq_stop(Seq *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.output.base, args, kwds);
}

static PyObject *Seq_out(Seq *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 1);
}

static PyObject *Seq_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"mainPlayer", "chnl", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &producer, &channel))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_SEQER)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a Seqer producer.");

        return NULL;
    }

    Seq *self = (Seq *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    Seqer *owner = (Seqer *)producer;
    if (owner->server != self->server || owner->dsp.base.sr != asig_server_get_sample_rate(server) || owner->dsp.base.bufsize != asig_server_get_buffer_size(
        server
    ))
    {
        PyErr_SetString(PyExc_ValueError, "Component and producer configurations must match.");
        Py_DECREF(self);

        return NULL;
    }

    self->main_player = Py_NewRef(producer);
    asig_status status = asig_seq_init(&self->dsp, &owner->dsp, channel, NULL);
    if (trigger_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Seq_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.output.base.stream);
    asig_object_play(&self->dsp.output.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed controls. */
static PyGetSetDef Seq_getset[] = {
    {"mul", (getter)Seq_get_mul, (setter)Seq_set_mul, NULL, NULL},
    {"add", (getter)Seq_get_add, (setter)Seq_set_add, NULL, NULL},
    {NULL}
};

/* Immutable server and stream identities. */
static PyMemberDef Seq_members[] = {
    {"server", T_OBJECT_EX, offsetof(Seq, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Seq, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling and control methods. */
static PyMethodDef Seq_methods[] =
{
    {"getServer", (PyCFunction)Seq_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Seq_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Seq_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Seq_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Seq_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)Seq_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Seq_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Seq_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Seq_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, numeric slots and properties. */
static PyType_Slot SeqType_slots[] = {
    {Py_tp_dealloc, Seq_dealloc},
    {Py_tp_doc, "Seq objects. Reads a channel from a Seqer."},
    {Py_tp_traverse, Seq_traverse},
    {Py_tp_clear, Seq_clear},
    {Py_tp_methods, Seq_methods},
    {Py_tp_members, Seq_members},
    {Py_tp_getset, Seq_getset},
    {Py_tp_new, Seq_new},
    {Py_nb_add, Seq_add},
    {Py_nb_subtract, Seq_sub},
    {Py_nb_multiply, Seq_multiply},
    {Py_nb_true_divide, Seq_div},
    {Py_nb_inplace_add, Seq_inplace_add},
    {Py_nb_inplace_subtract, Seq_inplace_sub},
    {Py_nb_inplace_multiply, Seq_inplace_multiply},
    {Py_nb_inplace_true_divide, Seq_inplace_div},
    {0, NULL}
};

/* Public extension identity. */
static PyType_Spec SeqType_spec =
{
    "_pyo.Seq_base",
    sizeof(Seq),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    SeqType_slots
};

PyTypeObject *PyoCreateSeqType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SeqType_spec, NULL);
}

/* Python ownership for the concrete Cloud native object. */
typedef struct
{
    asig_audio_HEAD
    PyObject *main_player;
    asig_cloud dsp;
} Cloud;

static void Cloud_compute_next_data_frame(Cloud *self)
{
    asig_cloud_process(&self->dsp);
}

static int Cloud_traverse(Cloud *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->main_player);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Cloud_clear(Cloud *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_cloud_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->main_player);
    Py_CLEAR(self->server);

    return 0;
}

static void Cloud_dealloc(Cloud *self)
{
    pyo_GC_UNTRACK(self);
    Cloud_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Cloud_getServer(Cloud *self)
{
    GET_SERVER
}

static PyObject *Cloud_getStream(Cloud *self)
{
    GET_STREAM
}

static PyObject *Cloud_setMul(Cloud *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *Cloud_setAdd(Cloud *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *Cloud_setDiv(Cloud *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *Cloud_setSub(Cloud *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *Cloud_multiply(Cloud *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Cloud_add(Cloud *self, PyObject *arg)
{
    ADD
}

static PyObject *Cloud_sub(Cloud *self, PyObject *arg)
{
    SUB
}

static PyObject *Cloud_div(Cloud *self, PyObject *arg)
{
    DIV
}

static PyObject *Cloud_inplace_multiply(Cloud *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Cloud_inplace_add(Cloud *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Cloud_inplace_sub(Cloud *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Cloud_inplace_div(Cloud *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Cloud_get_mul(Cloud *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.output.base.mul);
}

static int Cloud_set_mul(Cloud *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Cloud_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Cloud_get_add(Cloud *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.output.base.add);
}

static int Cloud_set_add(Cloud *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Cloud_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Cloud_play(Cloud *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 0);

    return result;
}

static PyObject *Cloud_stop(Cloud *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.output.base, args, kwds);
}

static PyObject *Cloud_out(Cloud *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 1);
}

static PyObject *Cloud_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"mainPlayer", "chnl", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &producer, &channel))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_CLOUDER)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a Clouder producer.");

        return NULL;
    }

    Cloud *self = (Cloud *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    Clouder *owner = (Clouder *)producer;
    if (owner->server != self->server || owner->dsp.base.sr != asig_server_get_sample_rate(server) || owner->dsp.base.bufsize != asig_server_get_buffer_size(
        server
    ))
    {
        PyErr_SetString(PyExc_ValueError, "Component and producer configurations must match.");
        Py_DECREF(self);

        return NULL;
    }

    self->main_player = Py_NewRef(producer);
    asig_status status = asig_cloud_init(&self->dsp, &owner->dsp, channel, NULL);
    if (trigger_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Cloud_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.output.base.stream);
    asig_object_play(&self->dsp.output.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed controls. */
static PyGetSetDef Cloud_getset[] = {
    {"mul", (getter)Cloud_get_mul, (setter)Cloud_set_mul, NULL, NULL},
    {"add", (getter)Cloud_get_add, (setter)Cloud_set_add, NULL, NULL},
    {NULL}
};

/* Immutable server and stream identities. */
static PyMemberDef Cloud_members[] = {
    {"server", T_OBJECT_EX, offsetof(Cloud, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Cloud, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling and control methods. */
static PyMethodDef Cloud_methods[] =
{
    {"getServer", (PyCFunction)Cloud_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Cloud_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Cloud_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Cloud_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Cloud_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)Cloud_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Cloud_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Cloud_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Cloud_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, numeric slots and properties. */
static PyType_Slot CloudType_slots[] = {
    {Py_tp_dealloc, Cloud_dealloc},
    {Py_tp_doc, "Cloud objects. Reads a channel from a Clouder."},
    {Py_tp_traverse, Cloud_traverse},
    {Py_tp_clear, Cloud_clear},
    {Py_tp_methods, Cloud_methods},
    {Py_tp_members, Cloud_members},
    {Py_tp_getset, Cloud_getset},
    {Py_tp_new, Cloud_new},
    {Py_nb_add, Cloud_add},
    {Py_nb_subtract, Cloud_sub},
    {Py_nb_multiply, Cloud_multiply},
    {Py_nb_true_divide, Cloud_div},
    {Py_nb_inplace_add, Cloud_inplace_add},
    {Py_nb_inplace_subtract, Cloud_inplace_sub},
    {Py_nb_inplace_multiply, Cloud_inplace_multiply},
    {Py_nb_inplace_true_divide, Cloud_inplace_div},
    {0, NULL}
};

/* Public extension identity. */
static PyType_Spec CloudType_spec =
{
    "_pyo.Cloud_base",
    sizeof(Cloud),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    CloudType_slots
};

PyTypeObject *PyoCreateCloudType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &CloudType_spec, NULL);
}

/* Python ownership for the concrete Beat native object. */
typedef struct
{
    asig_audio_HEAD
    PyObject *main_player;
    asig_beat dsp;
} Beat;

static void Beat_compute_next_data_frame(Beat *self)
{
    asig_beat_process(&self->dsp);
}

static int Beat_traverse(Beat *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->main_player);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Beat_clear(Beat *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_beat_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->main_player);
    Py_CLEAR(self->server);

    return 0;
}

static void Beat_dealloc(Beat *self)
{
    pyo_GC_UNTRACK(self);
    Beat_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Beat_getServer(Beat *self)
{
    GET_SERVER
}

static PyObject *Beat_getStream(Beat *self)
{
    GET_STREAM
}

static PyObject *Beat_setMul(Beat *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *Beat_setAdd(Beat *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *Beat_setDiv(Beat *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *Beat_setSub(Beat *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *Beat_multiply(Beat *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Beat_add(Beat *self, PyObject *arg)
{
    ADD
}

static PyObject *Beat_sub(Beat *self, PyObject *arg)
{
    SUB
}

static PyObject *Beat_div(Beat *self, PyObject *arg)
{
    DIV
}

static PyObject *Beat_inplace_multiply(Beat *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Beat_inplace_add(Beat *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Beat_inplace_sub(Beat *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Beat_inplace_div(Beat *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Beat_get_mul(Beat *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.output.base.mul);
}

static int Beat_set_mul(Beat *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Beat_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Beat_get_add(Beat *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.output.base.add);
}

static int Beat_set_add(Beat *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Beat_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Beat_play(Beat *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 0);

    return result;
}

static PyObject *Beat_stop(Beat *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.output.base, args, kwds);
}

static PyObject *Beat_out(Beat *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 1);
}

static PyObject *Beat_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"mainPlayer", "chnl", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &producer, &channel))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_BEATER)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a Beater producer.");

        return NULL;
    }

    Beat *self = (Beat *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    Beater *owner = (Beater *)producer;
    if (owner->server != self->server || owner->dsp.base.sr != asig_server_get_sample_rate(server) || owner->dsp.base.bufsize != asig_server_get_buffer_size(
        server
    ))
    {
        PyErr_SetString(PyExc_ValueError, "Component and producer configurations must match.");
        Py_DECREF(self);

        return NULL;
    }

    self->main_player = Py_NewRef(producer);
    asig_status status = asig_beat_init(&self->dsp, &owner->dsp, channel, NULL);
    if (trigger_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Beat_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.output.base.stream);
    asig_object_play(&self->dsp.output.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed controls. */
static PyGetSetDef Beat_getset[] = {
    {"mul", (getter)Beat_get_mul, (setter)Beat_set_mul, NULL, NULL},
    {"add", (getter)Beat_get_add, (setter)Beat_set_add, NULL, NULL},
    {NULL}
};

/* Immutable server and stream identities. */
static PyMemberDef Beat_members[] = {
    {"server", T_OBJECT_EX, offsetof(Beat, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Beat, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling and control methods. */
static PyMethodDef Beat_methods[] =
{
    {"getServer", (PyCFunction)Beat_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Beat_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Beat_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Beat_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Beat_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)Beat_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Beat_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Beat_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Beat_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, numeric slots and properties. */
static PyType_Slot BeatType_slots[] = {
    {Py_tp_dealloc, Beat_dealloc},
    {Py_tp_doc, "Beat objects. Reads a channel from a Beater."},
    {Py_tp_traverse, Beat_traverse},
    {Py_tp_clear, Beat_clear},
    {Py_tp_methods, Beat_methods},
    {Py_tp_members, Beat_members},
    {Py_tp_getset, Beat_getset},
    {Py_tp_new, Beat_new},
    {Py_nb_add, Beat_add},
    {Py_nb_subtract, Beat_sub},
    {Py_nb_multiply, Beat_multiply},
    {Py_nb_true_divide, Beat_div},
    {Py_nb_inplace_add, Beat_inplace_add},
    {Py_nb_inplace_subtract, Beat_inplace_sub},
    {Py_nb_inplace_multiply, Beat_inplace_multiply},
    {Py_nb_inplace_true_divide, Beat_inplace_div},
    {0, NULL}
};

/* Public extension identity. */
static PyType_Spec BeatType_spec =
{
    "_pyo.Beat_base",
    sizeof(Beat),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    BeatType_slots
};

PyTypeObject *PyoCreateBeatType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &BeatType_spec, NULL);
}

/* Python ownership for the concrete TrigBurst native object. */
typedef struct
{
    asig_audio_HEAD
    PyObject *main_player;
    asig_trig_burst dsp;
} TrigBurst;

static void TrigBurst_compute_next_data_frame(TrigBurst *self)
{
    asig_trig_burst_process(&self->dsp);
}

static int TrigBurst_traverse(TrigBurst *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->main_player);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int TrigBurst_clear(TrigBurst *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_trig_burst_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->main_player);
    Py_CLEAR(self->server);

    return 0;
}

static void TrigBurst_dealloc(TrigBurst *self)
{
    pyo_GC_UNTRACK(self);
    TrigBurst_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *TrigBurst_getServer(TrigBurst *self)
{
    GET_SERVER
}

static PyObject *TrigBurst_getStream(TrigBurst *self)
{
    GET_STREAM
}

static PyObject *TrigBurst_setMul(TrigBurst *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *TrigBurst_setAdd(TrigBurst *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *TrigBurst_setDiv(TrigBurst *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *TrigBurst_setSub(TrigBurst *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *TrigBurst_multiply(TrigBurst *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *TrigBurst_add(TrigBurst *self, PyObject *arg)
{
    ADD
}

static PyObject *TrigBurst_sub(TrigBurst *self, PyObject *arg)
{
    SUB
}

static PyObject *TrigBurst_div(TrigBurst *self, PyObject *arg)
{
    DIV
}

static PyObject *TrigBurst_inplace_multiply(TrigBurst *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *TrigBurst_inplace_add(TrigBurst *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *TrigBurst_inplace_sub(TrigBurst *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *TrigBurst_inplace_div(TrigBurst *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *TrigBurst_get_mul(TrigBurst *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.output.base.mul);
}

static int TrigBurst_set_mul(TrigBurst *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigBurst_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TrigBurst_get_add(TrigBurst *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.output.base.add);
}

static int TrigBurst_set_add(TrigBurst *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigBurst_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TrigBurst_play(TrigBurst *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 0);

    return result;
}

static PyObject *TrigBurst_stop(TrigBurst *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.output.base, args, kwds);
}

static PyObject *TrigBurst_out(TrigBurst *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 1);
}

static PyObject *TrigBurst_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"mainPlayer", "chnl", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &producer, &channel))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGBURSTER)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a TrigBurster producer.");

        return NULL;
    }

    TrigBurst *self = (TrigBurst *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    TrigBurster *owner = (TrigBurster *)producer;
    if (owner->server != self->server || owner->dsp.base.sr != asig_server_get_sample_rate(server) || owner->dsp.base.bufsize != asig_server_get_buffer_size(
        server
    ))
    {
        PyErr_SetString(PyExc_ValueError, "Component and producer configurations must match.");
        Py_DECREF(self);

        return NULL;
    }

    self->main_player = Py_NewRef(producer);
    asig_status status = asig_trig_burst_init(&self->dsp, &owner->dsp, channel, NULL);
    if (trigger_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TrigBurst_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.output.base.stream);
    asig_object_play(&self->dsp.output.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed controls. */
static PyGetSetDef TrigBurst_getset[] = {
    {"mul", (getter)TrigBurst_get_mul, (setter)TrigBurst_set_mul, NULL, NULL},
    {"add", (getter)TrigBurst_get_add, (setter)TrigBurst_set_add, NULL, NULL},
    {NULL}
};

/* Immutable server and stream identities. */
static PyMemberDef TrigBurst_members[] = {
    {"server", T_OBJECT_EX, offsetof(TrigBurst, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(TrigBurst, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling and control methods. */
static PyMethodDef TrigBurst_methods[] =
{
    {"getServer", (PyCFunction)TrigBurst_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TrigBurst_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)TrigBurst_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)TrigBurst_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)TrigBurst_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)TrigBurst_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)TrigBurst_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)TrigBurst_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)TrigBurst_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, numeric slots and properties. */
static PyType_Slot TrigBurstType_slots[] = {
    {Py_tp_dealloc, TrigBurst_dealloc},
    {Py_tp_doc, "TrigBurst objects. Reads a channel from a TrigBurster."},
    {Py_tp_traverse, TrigBurst_traverse},
    {Py_tp_clear, TrigBurst_clear},
    {Py_tp_methods, TrigBurst_methods},
    {Py_tp_members, TrigBurst_members},
    {Py_tp_getset, TrigBurst_getset},
    {Py_tp_new, TrigBurst_new},
    {Py_nb_add, TrigBurst_add},
    {Py_nb_subtract, TrigBurst_sub},
    {Py_nb_multiply, TrigBurst_multiply},
    {Py_nb_true_divide, TrigBurst_div},
    {Py_nb_inplace_add, TrigBurst_inplace_add},
    {Py_nb_inplace_subtract, TrigBurst_inplace_sub},
    {Py_nb_inplace_multiply, TrigBurst_inplace_multiply},
    {Py_nb_inplace_true_divide, TrigBurst_inplace_div},
    {0, NULL}
};

/* Public extension identity. */
static PyType_Spec TrigBurstType_spec =
{
    "_pyo.TrigBurst_base",
    sizeof(TrigBurst),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TrigBurstType_slots
};

PyTypeObject *PyoCreateTrigBurstType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TrigBurstType_spec, NULL);
}

/* Python ownership for the concrete BeatTapStream native object. */
typedef struct
{
    asig_audio_HEAD
    PyObject *main_player;
    asig_beat_tap_stream dsp;
} BeatTapStream;

static void BeatTapStream_compute_next_data_frame(BeatTapStream *self)
{
    asig_beat_tap_stream_process(&self->dsp);
}

static int BeatTapStream_traverse(BeatTapStream *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->main_player);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int BeatTapStream_clear(BeatTapStream *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_beat_tap_stream_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->main_player);
    Py_CLEAR(self->server);

    return 0;
}

static void BeatTapStream_dealloc(BeatTapStream *self)
{
    pyo_GC_UNTRACK(self);
    BeatTapStream_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *BeatTapStream_getServer(BeatTapStream *self)
{
    GET_SERVER
}

static PyObject *BeatTapStream_getStream(BeatTapStream *self)
{
    GET_STREAM
}

static PyObject *BeatTapStream_setMul(BeatTapStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *BeatTapStream_setAdd(BeatTapStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *BeatTapStream_setDiv(BeatTapStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *BeatTapStream_setSub(BeatTapStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *BeatTapStream_multiply(BeatTapStream *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *BeatTapStream_add(BeatTapStream *self, PyObject *arg)
{
    ADD
}

static PyObject *BeatTapStream_sub(BeatTapStream *self, PyObject *arg)
{
    SUB
}

static PyObject *BeatTapStream_div(BeatTapStream *self, PyObject *arg)
{
    DIV
}

static PyObject *BeatTapStream_inplace_multiply(BeatTapStream *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *BeatTapStream_inplace_add(BeatTapStream *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *BeatTapStream_inplace_sub(BeatTapStream *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *BeatTapStream_inplace_div(BeatTapStream *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *BeatTapStream_get_mul(BeatTapStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.output.base.mul);
}

static int BeatTapStream_set_mul(BeatTapStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = BeatTapStream_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *BeatTapStream_get_add(BeatTapStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.output.base.add);
}

static int BeatTapStream_set_add(BeatTapStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = BeatTapStream_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *BeatTapStream_play(BeatTapStream *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 0);

    return result;
}

static PyObject *BeatTapStream_stop(BeatTapStream *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.output.base, args, kwds);
}

static PyObject *BeatTapStream_out(BeatTapStream *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 1);
}

static PyObject *BeatTapStream_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"mainPlayer", "chnl", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &producer, &channel))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_BEATER)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a Beater producer.");

        return NULL;
    }

    BeatTapStream *self = (BeatTapStream *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    Beater *owner = (Beater *)producer;
    if (owner->server != self->server || owner->dsp.base.sr != asig_server_get_sample_rate(server) || owner->dsp.base.bufsize != asig_server_get_buffer_size(
        server
    ))
    {
        PyErr_SetString(PyExc_ValueError, "Component and producer configurations must match.");
        Py_DECREF(self);

        return NULL;
    }

    self->main_player = Py_NewRef(producer);
    asig_status status = asig_beat_tap_stream_init(&self->dsp, &owner->dsp, channel, NULL);
    if (trigger_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(BeatTapStream_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.output.base.stream);
    asig_object_play(&self->dsp.output.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed controls. */
static PyGetSetDef BeatTapStream_getset[] = {
    {"mul", (getter)BeatTapStream_get_mul, (setter)BeatTapStream_set_mul, NULL, NULL},
    {"add", (getter)BeatTapStream_get_add, (setter)BeatTapStream_set_add, NULL, NULL},
    {NULL}
};

/* Immutable server and stream identities. */
static PyMemberDef BeatTapStream_members[] = {
    {"server", T_OBJECT_EX, offsetof(BeatTapStream, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(BeatTapStream, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling and control methods. */
static PyMethodDef BeatTapStream_methods[] =
{
    {"getServer", (PyCFunction)BeatTapStream_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)BeatTapStream_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)BeatTapStream_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)BeatTapStream_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)BeatTapStream_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)BeatTapStream_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)BeatTapStream_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)BeatTapStream_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)BeatTapStream_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, numeric slots and properties. */
static PyType_Slot BeatTapStreamType_slots[] = {
    {Py_tp_dealloc, BeatTapStream_dealloc},
    {Py_tp_doc, "BeatTapStream objects. Reads the current tap from a Beater object."},
    {Py_tp_traverse, BeatTapStream_traverse},
    {Py_tp_clear, BeatTapStream_clear},
    {Py_tp_methods, BeatTapStream_methods},
    {Py_tp_members, BeatTapStream_members},
    {Py_tp_getset, BeatTapStream_getset},
    {Py_tp_new, BeatTapStream_new},
    {Py_nb_add, BeatTapStream_add},
    {Py_nb_subtract, BeatTapStream_sub},
    {Py_nb_multiply, BeatTapStream_multiply},
    {Py_nb_true_divide, BeatTapStream_div},
    {Py_nb_inplace_add, BeatTapStream_inplace_add},
    {Py_nb_inplace_subtract, BeatTapStream_inplace_sub},
    {Py_nb_inplace_multiply, BeatTapStream_inplace_multiply},
    {Py_nb_inplace_true_divide, BeatTapStream_inplace_div},
    {0, NULL}
};

/* Public extension identity. */
static PyType_Spec BeatTapStreamType_spec =
{
    "_pyo.BeatTapStream_base",
    sizeof(BeatTapStream),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    BeatTapStreamType_slots
};

PyTypeObject *PyoCreateBeatTapStreamType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &BeatTapStreamType_spec, NULL);
}

/* Python ownership for the concrete BeatAmpStream native object. */
typedef struct
{
    asig_audio_HEAD
    PyObject *main_player;
    asig_beat_amp_stream dsp;
} BeatAmpStream;

static void BeatAmpStream_compute_next_data_frame(BeatAmpStream *self)
{
    asig_beat_amp_stream_process(&self->dsp);
}

static int BeatAmpStream_traverse(BeatAmpStream *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->main_player);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int BeatAmpStream_clear(BeatAmpStream *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_beat_amp_stream_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->main_player);
    Py_CLEAR(self->server);

    return 0;
}

static void BeatAmpStream_dealloc(BeatAmpStream *self)
{
    pyo_GC_UNTRACK(self);
    BeatAmpStream_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *BeatAmpStream_getServer(BeatAmpStream *self)
{
    GET_SERVER
}

static PyObject *BeatAmpStream_getStream(BeatAmpStream *self)
{
    GET_STREAM
}

static PyObject *BeatAmpStream_setMul(BeatAmpStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *BeatAmpStream_setAdd(BeatAmpStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *BeatAmpStream_setDiv(BeatAmpStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *BeatAmpStream_setSub(BeatAmpStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *BeatAmpStream_multiply(BeatAmpStream *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *BeatAmpStream_add(BeatAmpStream *self, PyObject *arg)
{
    ADD
}

static PyObject *BeatAmpStream_sub(BeatAmpStream *self, PyObject *arg)
{
    SUB
}

static PyObject *BeatAmpStream_div(BeatAmpStream *self, PyObject *arg)
{
    DIV
}

static PyObject *BeatAmpStream_inplace_multiply(BeatAmpStream *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *BeatAmpStream_inplace_add(BeatAmpStream *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *BeatAmpStream_inplace_sub(BeatAmpStream *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *BeatAmpStream_inplace_div(BeatAmpStream *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *BeatAmpStream_get_mul(BeatAmpStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.output.base.mul);
}

static int BeatAmpStream_set_mul(BeatAmpStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = BeatAmpStream_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *BeatAmpStream_get_add(BeatAmpStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.output.base.add);
}

static int BeatAmpStream_set_add(BeatAmpStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = BeatAmpStream_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *BeatAmpStream_play(BeatAmpStream *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 0);

    return result;
}

static PyObject *BeatAmpStream_stop(BeatAmpStream *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.output.base, args, kwds);
}

static PyObject *BeatAmpStream_out(BeatAmpStream *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 1);
}

static PyObject *BeatAmpStream_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"mainPlayer", "chnl", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &producer, &channel))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_BEATER)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a Beater producer.");

        return NULL;
    }

    BeatAmpStream *self = (BeatAmpStream *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    Beater *owner = (Beater *)producer;
    if (owner->server != self->server || owner->dsp.base.sr != asig_server_get_sample_rate(server) || owner->dsp.base.bufsize != asig_server_get_buffer_size(
        server
    ))
    {
        PyErr_SetString(PyExc_ValueError, "Component and producer configurations must match.");
        Py_DECREF(self);

        return NULL;
    }

    self->main_player = Py_NewRef(producer);
    asig_status status = asig_beat_amp_stream_init(&self->dsp, &owner->dsp, channel, NULL);
    if (trigger_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(BeatAmpStream_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.output.base.stream);
    asig_object_play(&self->dsp.output.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed controls. */
static PyGetSetDef BeatAmpStream_getset[] = {
    {"mul", (getter)BeatAmpStream_get_mul, (setter)BeatAmpStream_set_mul, NULL, NULL},
    {"add", (getter)BeatAmpStream_get_add, (setter)BeatAmpStream_set_add, NULL, NULL},
    {NULL}
};

/* Immutable server and stream identities. */
static PyMemberDef BeatAmpStream_members[] = {
    {"server", T_OBJECT_EX, offsetof(BeatAmpStream, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(BeatAmpStream, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling and control methods. */
static PyMethodDef BeatAmpStream_methods[] =
{
    {"getServer", (PyCFunction)BeatAmpStream_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)BeatAmpStream_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)BeatAmpStream_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)BeatAmpStream_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)BeatAmpStream_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)BeatAmpStream_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)BeatAmpStream_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)BeatAmpStream_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)BeatAmpStream_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, numeric slots and properties. */
static PyType_Slot BeatAmpStreamType_slots[] = {
    {Py_tp_dealloc, BeatAmpStream_dealloc},
    {Py_tp_doc, "BeatAmpStream objects. Reads a amplitude channel from a Beater object."},
    {Py_tp_traverse, BeatAmpStream_traverse},
    {Py_tp_clear, BeatAmpStream_clear},
    {Py_tp_methods, BeatAmpStream_methods},
    {Py_tp_members, BeatAmpStream_members},
    {Py_tp_getset, BeatAmpStream_getset},
    {Py_tp_new, BeatAmpStream_new},
    {Py_nb_add, BeatAmpStream_add},
    {Py_nb_subtract, BeatAmpStream_sub},
    {Py_nb_multiply, BeatAmpStream_multiply},
    {Py_nb_true_divide, BeatAmpStream_div},
    {Py_nb_inplace_add, BeatAmpStream_inplace_add},
    {Py_nb_inplace_subtract, BeatAmpStream_inplace_sub},
    {Py_nb_inplace_multiply, BeatAmpStream_inplace_multiply},
    {Py_nb_inplace_true_divide, BeatAmpStream_inplace_div},
    {0, NULL}
};

/* Public extension identity. */
static PyType_Spec BeatAmpStreamType_spec =
{
    "_pyo.BeatAmpStream_base",
    sizeof(BeatAmpStream),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    BeatAmpStreamType_slots
};

PyTypeObject *PyoCreateBeatAmpStreamType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &BeatAmpStreamType_spec, NULL);
}

/* Python ownership for the concrete BeatDurStream native object. */
typedef struct
{
    asig_audio_HEAD
    PyObject *main_player;
    asig_beat_dur_stream dsp;
} BeatDurStream;

static void BeatDurStream_compute_next_data_frame(BeatDurStream *self)
{
    asig_beat_dur_stream_process(&self->dsp);
}

static int BeatDurStream_traverse(BeatDurStream *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->main_player);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int BeatDurStream_clear(BeatDurStream *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_beat_dur_stream_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->main_player);
    Py_CLEAR(self->server);

    return 0;
}

static void BeatDurStream_dealloc(BeatDurStream *self)
{
    pyo_GC_UNTRACK(self);
    BeatDurStream_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *BeatDurStream_getServer(BeatDurStream *self)
{
    GET_SERVER
}

static PyObject *BeatDurStream_getStream(BeatDurStream *self)
{
    GET_STREAM
}

static PyObject *BeatDurStream_setMul(BeatDurStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *BeatDurStream_setAdd(BeatDurStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *BeatDurStream_setDiv(BeatDurStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *BeatDurStream_setSub(BeatDurStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *BeatDurStream_multiply(BeatDurStream *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *BeatDurStream_add(BeatDurStream *self, PyObject *arg)
{
    ADD
}

static PyObject *BeatDurStream_sub(BeatDurStream *self, PyObject *arg)
{
    SUB
}

static PyObject *BeatDurStream_div(BeatDurStream *self, PyObject *arg)
{
    DIV
}

static PyObject *BeatDurStream_inplace_multiply(BeatDurStream *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *BeatDurStream_inplace_add(BeatDurStream *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *BeatDurStream_inplace_sub(BeatDurStream *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *BeatDurStream_inplace_div(BeatDurStream *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *BeatDurStream_get_mul(BeatDurStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.output.base.mul);
}

static int BeatDurStream_set_mul(BeatDurStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = BeatDurStream_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *BeatDurStream_get_add(BeatDurStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.output.base.add);
}

static int BeatDurStream_set_add(BeatDurStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = BeatDurStream_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *BeatDurStream_play(BeatDurStream *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 0);

    return result;
}

static PyObject *BeatDurStream_stop(BeatDurStream *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.output.base, args, kwds);
}

static PyObject *BeatDurStream_out(BeatDurStream *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 1);
}

static PyObject *BeatDurStream_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"mainPlayer", "chnl", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &producer, &channel))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_BEATER)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a Beater producer.");

        return NULL;
    }

    BeatDurStream *self = (BeatDurStream *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    Beater *owner = (Beater *)producer;
    if (owner->server != self->server || owner->dsp.base.sr != asig_server_get_sample_rate(server) || owner->dsp.base.bufsize != asig_server_get_buffer_size(
        server
    ))
    {
        PyErr_SetString(PyExc_ValueError, "Component and producer configurations must match.");
        Py_DECREF(self);

        return NULL;
    }

    self->main_player = Py_NewRef(producer);
    asig_status status = asig_beat_dur_stream_init(&self->dsp, &owner->dsp, channel, NULL);
    if (trigger_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(BeatDurStream_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.output.base.stream);
    asig_object_play(&self->dsp.output.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed controls. */
static PyGetSetDef BeatDurStream_getset[] = {
    {"mul", (getter)BeatDurStream_get_mul, (setter)BeatDurStream_set_mul, NULL, NULL},
    {"add", (getter)BeatDurStream_get_add, (setter)BeatDurStream_set_add, NULL, NULL},
    {NULL}
};

/* Immutable server and stream identities. */
static PyMemberDef BeatDurStream_members[] = {
    {"server", T_OBJECT_EX, offsetof(BeatDurStream, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(BeatDurStream, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling and control methods. */
static PyMethodDef BeatDurStream_methods[] =
{
    {"getServer", (PyCFunction)BeatDurStream_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)BeatDurStream_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)BeatDurStream_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)BeatDurStream_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)BeatDurStream_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)BeatDurStream_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)BeatDurStream_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)BeatDurStream_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)BeatDurStream_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, numeric slots and properties. */
static PyType_Slot BeatDurStreamType_slots[] = {
    {Py_tp_dealloc, BeatDurStream_dealloc},
    {Py_tp_doc, "BeatDurStream objects. Reads a duration channel from a Beater object."},
    {Py_tp_traverse, BeatDurStream_traverse},
    {Py_tp_clear, BeatDurStream_clear},
    {Py_tp_methods, BeatDurStream_methods},
    {Py_tp_members, BeatDurStream_members},
    {Py_tp_getset, BeatDurStream_getset},
    {Py_tp_new, BeatDurStream_new},
    {Py_nb_add, BeatDurStream_add},
    {Py_nb_subtract, BeatDurStream_sub},
    {Py_nb_multiply, BeatDurStream_multiply},
    {Py_nb_true_divide, BeatDurStream_div},
    {Py_nb_inplace_add, BeatDurStream_inplace_add},
    {Py_nb_inplace_subtract, BeatDurStream_inplace_sub},
    {Py_nb_inplace_multiply, BeatDurStream_inplace_multiply},
    {Py_nb_inplace_true_divide, BeatDurStream_inplace_div},
    {0, NULL}
};

/* Public extension identity. */
static PyType_Spec BeatDurStreamType_spec =
{
    "_pyo.BeatDurStream_base",
    sizeof(BeatDurStream),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    BeatDurStreamType_slots
};

PyTypeObject *PyoCreateBeatDurStreamType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &BeatDurStreamType_spec, NULL);
}

/* Python ownership for the concrete BeatEndStream native object. */
typedef struct
{
    asig_audio_HEAD
    PyObject *main_player;
    asig_beat_end_stream dsp;
} BeatEndStream;

static void BeatEndStream_compute_next_data_frame(BeatEndStream *self)
{
    asig_beat_end_stream_process(&self->dsp);
}

static int BeatEndStream_traverse(BeatEndStream *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->main_player);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int BeatEndStream_clear(BeatEndStream *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_beat_end_stream_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->main_player);
    Py_CLEAR(self->server);

    return 0;
}

static void BeatEndStream_dealloc(BeatEndStream *self)
{
    pyo_GC_UNTRACK(self);
    BeatEndStream_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *BeatEndStream_getServer(BeatEndStream *self)
{
    GET_SERVER
}

static PyObject *BeatEndStream_getStream(BeatEndStream *self)
{
    GET_STREAM
}

static PyObject *BeatEndStream_setMul(BeatEndStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *BeatEndStream_setAdd(BeatEndStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *BeatEndStream_setDiv(BeatEndStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *BeatEndStream_setSub(BeatEndStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *BeatEndStream_multiply(BeatEndStream *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *BeatEndStream_add(BeatEndStream *self, PyObject *arg)
{
    ADD
}

static PyObject *BeatEndStream_sub(BeatEndStream *self, PyObject *arg)
{
    SUB
}

static PyObject *BeatEndStream_div(BeatEndStream *self, PyObject *arg)
{
    DIV
}

static PyObject *BeatEndStream_inplace_multiply(BeatEndStream *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *BeatEndStream_inplace_add(BeatEndStream *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *BeatEndStream_inplace_sub(BeatEndStream *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *BeatEndStream_inplace_div(BeatEndStream *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *BeatEndStream_get_mul(BeatEndStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.output.base.mul);
}

static int BeatEndStream_set_mul(BeatEndStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = BeatEndStream_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *BeatEndStream_get_add(BeatEndStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.output.base.add);
}

static int BeatEndStream_set_add(BeatEndStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = BeatEndStream_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *BeatEndStream_play(BeatEndStream *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 0);

    return result;
}

static PyObject *BeatEndStream_stop(BeatEndStream *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.output.base, args, kwds);
}

static PyObject *BeatEndStream_out(BeatEndStream *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 1);
}

static PyObject *BeatEndStream_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"mainPlayer", "chnl", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &producer, &channel))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_BEATER)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a Beater producer.");

        return NULL;
    }

    BeatEndStream *self = (BeatEndStream *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    Beater *owner = (Beater *)producer;
    if (owner->server != self->server || owner->dsp.base.sr != asig_server_get_sample_rate(server) || owner->dsp.base.bufsize != asig_server_get_buffer_size(
        server
    ))
    {
        PyErr_SetString(PyExc_ValueError, "Component and producer configurations must match.");
        Py_DECREF(self);

        return NULL;
    }

    self->main_player = Py_NewRef(producer);
    asig_status status = asig_beat_end_stream_init(&self->dsp, &owner->dsp, channel, NULL);
    if (trigger_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(BeatEndStream_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.output.base.stream);
    asig_object_play(&self->dsp.output.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed controls. */
static PyGetSetDef BeatEndStream_getset[] = {
    {"mul", (getter)BeatEndStream_get_mul, (setter)BeatEndStream_set_mul, NULL, NULL},
    {"add", (getter)BeatEndStream_get_add, (setter)BeatEndStream_set_add, NULL, NULL},
    {NULL}
};

/* Immutable server and stream identities. */
static PyMemberDef BeatEndStream_members[] = {
    {"server", T_OBJECT_EX, offsetof(BeatEndStream, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(BeatEndStream, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling and control methods. */
static PyMethodDef BeatEndStream_methods[] =
{
    {"getServer", (PyCFunction)BeatEndStream_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)BeatEndStream_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)BeatEndStream_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)BeatEndStream_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)BeatEndStream_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)BeatEndStream_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)BeatEndStream_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)BeatEndStream_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)BeatEndStream_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, numeric slots and properties. */
static PyType_Slot BeatEndStreamType_slots[] = {
    {Py_tp_dealloc, BeatEndStream_dealloc},
    {Py_tp_doc, "BeatEndStream objects. Reads a duration channel from a Beater object."},
    {Py_tp_traverse, BeatEndStream_traverse},
    {Py_tp_clear, BeatEndStream_clear},
    {Py_tp_methods, BeatEndStream_methods},
    {Py_tp_members, BeatEndStream_members},
    {Py_tp_getset, BeatEndStream_getset},
    {Py_tp_new, BeatEndStream_new},
    {Py_nb_add, BeatEndStream_add},
    {Py_nb_subtract, BeatEndStream_sub},
    {Py_nb_multiply, BeatEndStream_multiply},
    {Py_nb_true_divide, BeatEndStream_div},
    {Py_nb_inplace_add, BeatEndStream_inplace_add},
    {Py_nb_inplace_subtract, BeatEndStream_inplace_sub},
    {Py_nb_inplace_multiply, BeatEndStream_inplace_multiply},
    {Py_nb_inplace_true_divide, BeatEndStream_inplace_div},
    {0, NULL}
};

/* Public extension identity. */
static PyType_Spec BeatEndStreamType_spec =
{
    "_pyo.BeatEndStream_base",
    sizeof(BeatEndStream),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    BeatEndStreamType_slots
};

PyTypeObject *PyoCreateBeatEndStreamType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &BeatEndStreamType_spec, NULL);
}

/* Python ownership for the concrete TrigBurstTapStream native object. */
typedef struct
{
    asig_audio_HEAD
    PyObject *main_player;
    asig_trig_burst_tap_stream dsp;
} TrigBurstTapStream;

static void TrigBurstTapStream_compute_next_data_frame(TrigBurstTapStream *self)
{
    asig_trig_burst_tap_stream_process(&self->dsp);
}

static int TrigBurstTapStream_traverse(TrigBurstTapStream *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->main_player);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int TrigBurstTapStream_clear(TrigBurstTapStream *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_trig_burst_tap_stream_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->main_player);
    Py_CLEAR(self->server);

    return 0;
}

static void TrigBurstTapStream_dealloc(TrigBurstTapStream *self)
{
    pyo_GC_UNTRACK(self);
    TrigBurstTapStream_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *TrigBurstTapStream_getServer(TrigBurstTapStream *self)
{
    GET_SERVER
}

static PyObject *TrigBurstTapStream_getStream(TrigBurstTapStream *self)
{
    GET_STREAM
}

static PyObject *TrigBurstTapStream_setMul(TrigBurstTapStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *TrigBurstTapStream_setAdd(TrigBurstTapStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *TrigBurstTapStream_setDiv(TrigBurstTapStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *TrigBurstTapStream_setSub(TrigBurstTapStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *TrigBurstTapStream_multiply(TrigBurstTapStream *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *TrigBurstTapStream_add(TrigBurstTapStream *self, PyObject *arg)
{
    ADD
}

static PyObject *TrigBurstTapStream_sub(TrigBurstTapStream *self, PyObject *arg)
{
    SUB
}

static PyObject *TrigBurstTapStream_div(TrigBurstTapStream *self, PyObject *arg)
{
    DIV
}

static PyObject *TrigBurstTapStream_inplace_multiply(TrigBurstTapStream *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *TrigBurstTapStream_inplace_add(TrigBurstTapStream *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *TrigBurstTapStream_inplace_sub(TrigBurstTapStream *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *TrigBurstTapStream_inplace_div(TrigBurstTapStream *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *TrigBurstTapStream_get_mul(TrigBurstTapStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.output.base.mul);
}

static int TrigBurstTapStream_set_mul(TrigBurstTapStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigBurstTapStream_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TrigBurstTapStream_get_add(TrigBurstTapStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.output.base.add);
}

static int TrigBurstTapStream_set_add(TrigBurstTapStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigBurstTapStream_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TrigBurstTapStream_play(TrigBurstTapStream *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 0);

    return result;
}

static PyObject *TrigBurstTapStream_stop(TrigBurstTapStream *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.output.base, args, kwds);
}

static PyObject *TrigBurstTapStream_out(TrigBurstTapStream *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 1);
}

static PyObject *TrigBurstTapStream_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"mainPlayer", "chnl", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &producer, &channel))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGBURSTER)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a TrigBurster producer.");

        return NULL;
    }

    TrigBurstTapStream *self = (TrigBurstTapStream *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    TrigBurster *owner = (TrigBurster *)producer;
    if (owner->server != self->server || owner->dsp.base.sr != asig_server_get_sample_rate(server) || owner->dsp.base.bufsize != asig_server_get_buffer_size(
        server
    ))
    {
        PyErr_SetString(PyExc_ValueError, "Component and producer configurations must match.");
        Py_DECREF(self);

        return NULL;
    }

    self->main_player = Py_NewRef(producer);
    asig_status status = asig_trig_burst_tap_stream_init(&self->dsp, &owner->dsp, channel, NULL);
    if (trigger_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TrigBurstTapStream_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.output.base.stream);
    asig_object_play(&self->dsp.output.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed controls. */
static PyGetSetDef TrigBurstTapStream_getset[] = {
    {"mul", (getter)TrigBurstTapStream_get_mul, (setter)TrigBurstTapStream_set_mul, NULL, NULL},
    {"add", (getter)TrigBurstTapStream_get_add, (setter)TrigBurstTapStream_set_add, NULL, NULL},
    {NULL}
};

/* Immutable server and stream identities. */
static PyMemberDef TrigBurstTapStream_members[] = {
    {"server", T_OBJECT_EX, offsetof(TrigBurstTapStream, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(TrigBurstTapStream, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling and control methods. */
static PyMethodDef TrigBurstTapStream_methods[] =
{
    {"getServer", (PyCFunction)TrigBurstTapStream_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TrigBurstTapStream_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)TrigBurstTapStream_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)TrigBurstTapStream_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)TrigBurstTapStream_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)TrigBurstTapStream_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)TrigBurstTapStream_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)TrigBurstTapStream_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)TrigBurstTapStream_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, numeric slots and properties. */
static PyType_Slot TrigBurstTapStreamType_slots[] = {
    {Py_tp_dealloc, TrigBurstTapStream_dealloc},
    {Py_tp_doc, "TrigBurstTapStream objects. Reads the current tap from a TrigBurster object."},
    {Py_tp_traverse, TrigBurstTapStream_traverse},
    {Py_tp_clear, TrigBurstTapStream_clear},
    {Py_tp_methods, TrigBurstTapStream_methods},
    {Py_tp_members, TrigBurstTapStream_members},
    {Py_tp_getset, TrigBurstTapStream_getset},
    {Py_tp_new, TrigBurstTapStream_new},
    {Py_nb_add, TrigBurstTapStream_add},
    {Py_nb_subtract, TrigBurstTapStream_sub},
    {Py_nb_multiply, TrigBurstTapStream_multiply},
    {Py_nb_true_divide, TrigBurstTapStream_div},
    {Py_nb_inplace_add, TrigBurstTapStream_inplace_add},
    {Py_nb_inplace_subtract, TrigBurstTapStream_inplace_sub},
    {Py_nb_inplace_multiply, TrigBurstTapStream_inplace_multiply},
    {Py_nb_inplace_true_divide, TrigBurstTapStream_inplace_div},
    {0, NULL}
};

/* Public extension identity. */
static PyType_Spec TrigBurstTapStreamType_spec =
{
    "_pyo.TrigBurstTapStream_base",
    sizeof(TrigBurstTapStream),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TrigBurstTapStreamType_slots
};

PyTypeObject *PyoCreateTrigBurstTapStreamType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TrigBurstTapStreamType_spec, NULL);
}

/* Python ownership for the concrete TrigBurstAmpStream native object. */
typedef struct
{
    asig_audio_HEAD
    PyObject *main_player;
    asig_trig_burst_amp_stream dsp;
} TrigBurstAmpStream;

static void TrigBurstAmpStream_compute_next_data_frame(TrigBurstAmpStream *self)
{
    asig_trig_burst_amp_stream_process(&self->dsp);
}

static int TrigBurstAmpStream_traverse(TrigBurstAmpStream *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->main_player);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int TrigBurstAmpStream_clear(TrigBurstAmpStream *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_trig_burst_amp_stream_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->main_player);
    Py_CLEAR(self->server);

    return 0;
}

static void TrigBurstAmpStream_dealloc(TrigBurstAmpStream *self)
{
    pyo_GC_UNTRACK(self);
    TrigBurstAmpStream_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *TrigBurstAmpStream_getServer(TrigBurstAmpStream *self)
{
    GET_SERVER
}

static PyObject *TrigBurstAmpStream_getStream(TrigBurstAmpStream *self)
{
    GET_STREAM
}

static PyObject *TrigBurstAmpStream_setMul(TrigBurstAmpStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *TrigBurstAmpStream_setAdd(TrigBurstAmpStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *TrigBurstAmpStream_setDiv(TrigBurstAmpStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *TrigBurstAmpStream_setSub(TrigBurstAmpStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *TrigBurstAmpStream_multiply(TrigBurstAmpStream *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *TrigBurstAmpStream_add(TrigBurstAmpStream *self, PyObject *arg)
{
    ADD
}

static PyObject *TrigBurstAmpStream_sub(TrigBurstAmpStream *self, PyObject *arg)
{
    SUB
}

static PyObject *TrigBurstAmpStream_div(TrigBurstAmpStream *self, PyObject *arg)
{
    DIV
}

static PyObject *TrigBurstAmpStream_inplace_multiply(TrigBurstAmpStream *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *TrigBurstAmpStream_inplace_add(TrigBurstAmpStream *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *TrigBurstAmpStream_inplace_sub(TrigBurstAmpStream *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *TrigBurstAmpStream_inplace_div(TrigBurstAmpStream *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *TrigBurstAmpStream_get_mul(TrigBurstAmpStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.output.base.mul);
}

static int TrigBurstAmpStream_set_mul(TrigBurstAmpStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigBurstAmpStream_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TrigBurstAmpStream_get_add(TrigBurstAmpStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.output.base.add);
}

static int TrigBurstAmpStream_set_add(TrigBurstAmpStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigBurstAmpStream_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TrigBurstAmpStream_play(TrigBurstAmpStream *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 0);

    return result;
}

static PyObject *TrigBurstAmpStream_stop(TrigBurstAmpStream *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.output.base, args, kwds);
}

static PyObject *TrigBurstAmpStream_out(TrigBurstAmpStream *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 1);
}

static PyObject *TrigBurstAmpStream_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"mainPlayer", "chnl", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &producer, &channel))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGBURSTER)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a TrigBurster producer.");

        return NULL;
    }

    TrigBurstAmpStream *self = (TrigBurstAmpStream *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    TrigBurster *owner = (TrigBurster *)producer;
    if (owner->server != self->server || owner->dsp.base.sr != asig_server_get_sample_rate(server) || owner->dsp.base.bufsize != asig_server_get_buffer_size(
        server
    ))
    {
        PyErr_SetString(PyExc_ValueError, "Component and producer configurations must match.");
        Py_DECREF(self);

        return NULL;
    }

    self->main_player = Py_NewRef(producer);
    asig_status status = asig_trig_burst_amp_stream_init(&self->dsp, &owner->dsp, channel, NULL);
    if (trigger_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TrigBurstAmpStream_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.output.base.stream);
    asig_object_play(&self->dsp.output.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed controls. */
static PyGetSetDef TrigBurstAmpStream_getset[] = {
    {"mul", (getter)TrigBurstAmpStream_get_mul, (setter)TrigBurstAmpStream_set_mul, NULL, NULL},
    {"add", (getter)TrigBurstAmpStream_get_add, (setter)TrigBurstAmpStream_set_add, NULL, NULL},
    {NULL}
};

/* Immutable server and stream identities. */
static PyMemberDef TrigBurstAmpStream_members[] = {
    {"server", T_OBJECT_EX, offsetof(TrigBurstAmpStream, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(TrigBurstAmpStream, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling and control methods. */
static PyMethodDef TrigBurstAmpStream_methods[] =
{
    {"getServer", (PyCFunction)TrigBurstAmpStream_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TrigBurstAmpStream_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)TrigBurstAmpStream_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)TrigBurstAmpStream_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)TrigBurstAmpStream_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)TrigBurstAmpStream_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)TrigBurstAmpStream_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)TrigBurstAmpStream_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)TrigBurstAmpStream_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, numeric slots and properties. */
static PyType_Slot TrigBurstAmpStreamType_slots[] = {
    {Py_tp_dealloc, TrigBurstAmpStream_dealloc},
    {Py_tp_doc, "TrigBurstAmpStream objects. Reads a amplitude channel from a TrigBurster object."},
    {Py_tp_traverse, TrigBurstAmpStream_traverse},
    {Py_tp_clear, TrigBurstAmpStream_clear},
    {Py_tp_methods, TrigBurstAmpStream_methods},
    {Py_tp_members, TrigBurstAmpStream_members},
    {Py_tp_getset, TrigBurstAmpStream_getset},
    {Py_tp_new, TrigBurstAmpStream_new},
    {Py_nb_add, TrigBurstAmpStream_add},
    {Py_nb_subtract, TrigBurstAmpStream_sub},
    {Py_nb_multiply, TrigBurstAmpStream_multiply},
    {Py_nb_true_divide, TrigBurstAmpStream_div},
    {Py_nb_inplace_add, TrigBurstAmpStream_inplace_add},
    {Py_nb_inplace_subtract, TrigBurstAmpStream_inplace_sub},
    {Py_nb_inplace_multiply, TrigBurstAmpStream_inplace_multiply},
    {Py_nb_inplace_true_divide, TrigBurstAmpStream_inplace_div},
    {0, NULL}
};

/* Public extension identity. */
static PyType_Spec TrigBurstAmpStreamType_spec =
{
    "_pyo.TrigBurstAmpStream_base",
    sizeof(TrigBurstAmpStream),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TrigBurstAmpStreamType_slots
};

PyTypeObject *PyoCreateTrigBurstAmpStreamType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TrigBurstAmpStreamType_spec, NULL);
}

/* Python ownership for the concrete TrigBurstDurStream native object. */
typedef struct
{
    asig_audio_HEAD
    PyObject *main_player;
    asig_trig_burst_dur_stream dsp;
} TrigBurstDurStream;

static void TrigBurstDurStream_compute_next_data_frame(TrigBurstDurStream *self)
{
    asig_trig_burst_dur_stream_process(&self->dsp);
}

static int TrigBurstDurStream_traverse(TrigBurstDurStream *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->main_player);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int TrigBurstDurStream_clear(TrigBurstDurStream *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_trig_burst_dur_stream_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->main_player);
    Py_CLEAR(self->server);

    return 0;
}

static void TrigBurstDurStream_dealloc(TrigBurstDurStream *self)
{
    pyo_GC_UNTRACK(self);
    TrigBurstDurStream_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *TrigBurstDurStream_getServer(TrigBurstDurStream *self)
{
    GET_SERVER
}

static PyObject *TrigBurstDurStream_getStream(TrigBurstDurStream *self)
{
    GET_STREAM
}

static PyObject *TrigBurstDurStream_setMul(TrigBurstDurStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *TrigBurstDurStream_setAdd(TrigBurstDurStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *TrigBurstDurStream_setDiv(TrigBurstDurStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *TrigBurstDurStream_setSub(TrigBurstDurStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *TrigBurstDurStream_multiply(TrigBurstDurStream *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *TrigBurstDurStream_add(TrigBurstDurStream *self, PyObject *arg)
{
    ADD
}

static PyObject *TrigBurstDurStream_sub(TrigBurstDurStream *self, PyObject *arg)
{
    SUB
}

static PyObject *TrigBurstDurStream_div(TrigBurstDurStream *self, PyObject *arg)
{
    DIV
}

static PyObject *TrigBurstDurStream_inplace_multiply(TrigBurstDurStream *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *TrigBurstDurStream_inplace_add(TrigBurstDurStream *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *TrigBurstDurStream_inplace_sub(TrigBurstDurStream *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *TrigBurstDurStream_inplace_div(TrigBurstDurStream *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *TrigBurstDurStream_get_mul(TrigBurstDurStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.output.base.mul);
}

static int TrigBurstDurStream_set_mul(TrigBurstDurStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigBurstDurStream_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TrigBurstDurStream_get_add(TrigBurstDurStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.output.base.add);
}

static int TrigBurstDurStream_set_add(TrigBurstDurStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigBurstDurStream_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TrigBurstDurStream_play(TrigBurstDurStream *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 0);

    return result;
}

static PyObject *TrigBurstDurStream_stop(TrigBurstDurStream *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.output.base, args, kwds);
}

static PyObject *TrigBurstDurStream_out(TrigBurstDurStream *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 1);
}

static PyObject *TrigBurstDurStream_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"mainPlayer", "chnl", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &producer, &channel))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGBURSTER)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a TrigBurster producer.");

        return NULL;
    }

    TrigBurstDurStream *self = (TrigBurstDurStream *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    TrigBurster *owner = (TrigBurster *)producer;
    if (owner->server != self->server || owner->dsp.base.sr != asig_server_get_sample_rate(server) || owner->dsp.base.bufsize != asig_server_get_buffer_size(
        server
    ))
    {
        PyErr_SetString(PyExc_ValueError, "Component and producer configurations must match.");
        Py_DECREF(self);

        return NULL;
    }

    self->main_player = Py_NewRef(producer);
    asig_status status = asig_trig_burst_dur_stream_init(&self->dsp, &owner->dsp, channel, NULL);
    if (trigger_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TrigBurstDurStream_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.output.base.stream);
    asig_object_play(&self->dsp.output.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed controls. */
static PyGetSetDef TrigBurstDurStream_getset[] = {
    {"mul", (getter)TrigBurstDurStream_get_mul, (setter)TrigBurstDurStream_set_mul, NULL, NULL},
    {"add", (getter)TrigBurstDurStream_get_add, (setter)TrigBurstDurStream_set_add, NULL, NULL},
    {NULL}
};

/* Immutable server and stream identities. */
static PyMemberDef TrigBurstDurStream_members[] = {
    {"server", T_OBJECT_EX, offsetof(TrigBurstDurStream, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(TrigBurstDurStream, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling and control methods. */
static PyMethodDef TrigBurstDurStream_methods[] =
{
    {"getServer", (PyCFunction)TrigBurstDurStream_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TrigBurstDurStream_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)TrigBurstDurStream_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)TrigBurstDurStream_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)TrigBurstDurStream_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)TrigBurstDurStream_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)TrigBurstDurStream_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)TrigBurstDurStream_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)TrigBurstDurStream_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, numeric slots and properties. */
static PyType_Slot TrigBurstDurStreamType_slots[] = {
    {Py_tp_dealloc, TrigBurstDurStream_dealloc},
    {Py_tp_doc, "TrigBurstDurStream objects. Reads a duration channel from a TrigBurster object."},
    {Py_tp_traverse, TrigBurstDurStream_traverse},
    {Py_tp_clear, TrigBurstDurStream_clear},
    {Py_tp_methods, TrigBurstDurStream_methods},
    {Py_tp_members, TrigBurstDurStream_members},
    {Py_tp_getset, TrigBurstDurStream_getset},
    {Py_tp_new, TrigBurstDurStream_new},
    {Py_nb_add, TrigBurstDurStream_add},
    {Py_nb_subtract, TrigBurstDurStream_sub},
    {Py_nb_multiply, TrigBurstDurStream_multiply},
    {Py_nb_true_divide, TrigBurstDurStream_div},
    {Py_nb_inplace_add, TrigBurstDurStream_inplace_add},
    {Py_nb_inplace_subtract, TrigBurstDurStream_inplace_sub},
    {Py_nb_inplace_multiply, TrigBurstDurStream_inplace_multiply},
    {Py_nb_inplace_true_divide, TrigBurstDurStream_inplace_div},
    {0, NULL}
};

/* Public extension identity. */
static PyType_Spec TrigBurstDurStreamType_spec =
{
    "_pyo.TrigBurstDurStream_base",
    sizeof(TrigBurstDurStream),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TrigBurstDurStreamType_slots
};

PyTypeObject *PyoCreateTrigBurstDurStreamType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TrigBurstDurStreamType_spec, NULL);
}

/* Python ownership for the concrete TrigBurstEndStream native object. */
typedef struct
{
    asig_audio_HEAD
    PyObject *main_player;
    asig_trig_burst_end_stream dsp;
} TrigBurstEndStream;

static void TrigBurstEndStream_compute_next_data_frame(TrigBurstEndStream *self)
{
    asig_trig_burst_end_stream_process(&self->dsp);
}

static int TrigBurstEndStream_traverse(TrigBurstEndStream *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->main_player);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int TrigBurstEndStream_clear(TrigBurstEndStream *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_trig_burst_end_stream_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->main_player);
    Py_CLEAR(self->server);

    return 0;
}

static void TrigBurstEndStream_dealloc(TrigBurstEndStream *self)
{
    pyo_GC_UNTRACK(self);
    TrigBurstEndStream_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *TrigBurstEndStream_getServer(TrigBurstEndStream *self)
{
    GET_SERVER
}

static PyObject *TrigBurstEndStream_getStream(TrigBurstEndStream *self)
{
    GET_STREAM
}

static PyObject *TrigBurstEndStream_setMul(TrigBurstEndStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *TrigBurstEndStream_setAdd(TrigBurstEndStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *TrigBurstEndStream_setDiv(TrigBurstEndStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.output.base);
}

static PyObject *TrigBurstEndStream_setSub(TrigBurstEndStream *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.output.base);
}

static PyObject *TrigBurstEndStream_multiply(TrigBurstEndStream *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *TrigBurstEndStream_add(TrigBurstEndStream *self, PyObject *arg)
{
    ADD
}

static PyObject *TrigBurstEndStream_sub(TrigBurstEndStream *self, PyObject *arg)
{
    SUB
}

static PyObject *TrigBurstEndStream_div(TrigBurstEndStream *self, PyObject *arg)
{
    DIV
}

static PyObject *TrigBurstEndStream_inplace_multiply(TrigBurstEndStream *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *TrigBurstEndStream_inplace_add(TrigBurstEndStream *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *TrigBurstEndStream_inplace_sub(TrigBurstEndStream *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *TrigBurstEndStream_inplace_div(TrigBurstEndStream *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *TrigBurstEndStream_get_mul(TrigBurstEndStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.output.base.mul);
}

static int TrigBurstEndStream_set_mul(TrigBurstEndStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigBurstEndStream_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TrigBurstEndStream_get_add(TrigBurstEndStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.output.base.add);
}

static int TrigBurstEndStream_set_add(TrigBurstEndStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigBurstEndStream_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TrigBurstEndStream_play(TrigBurstEndStream *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 0);

    return result;
}

static PyObject *TrigBurstEndStream_stop(TrigBurstEndStream *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.output.base, args, kwds);
}

static PyObject *TrigBurstEndStream_out(TrigBurstEndStream *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.output.base, args, kwds, 1);
}

static PyObject *TrigBurstEndStream_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"mainPlayer", "chnl", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &producer, &channel))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGBURSTER)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a TrigBurster producer.");

        return NULL;
    }

    TrigBurstEndStream *self = (TrigBurstEndStream *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    TrigBurster *owner = (TrigBurster *)producer;
    if (owner->server != self->server || owner->dsp.base.sr != asig_server_get_sample_rate(server) || owner->dsp.base.bufsize != asig_server_get_buffer_size(
        server
    ))
    {
        PyErr_SetString(PyExc_ValueError, "Component and producer configurations must match.");
        Py_DECREF(self);

        return NULL;
    }

    self->main_player = Py_NewRef(producer);
    asig_status status = asig_trig_burst_end_stream_init(&self->dsp, &owner->dsp, channel, NULL);
    if (trigger_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TrigBurstEndStream_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.output.base.stream);
    asig_object_play(&self->dsp.output.base);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed controls. */
static PyGetSetDef TrigBurstEndStream_getset[] = {
    {"mul", (getter)TrigBurstEndStream_get_mul, (setter)TrigBurstEndStream_set_mul, NULL, NULL},
    {"add", (getter)TrigBurstEndStream_get_add, (setter)TrigBurstEndStream_set_add, NULL, NULL},
    {NULL}
};

/* Immutable server and stream identities. */
static PyMemberDef TrigBurstEndStream_members[] = {
    {"server", T_OBJECT_EX, offsetof(TrigBurstEndStream, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(TrigBurstEndStream, stream), READONLY, "Stream."},
    {NULL}
};

/* Public scheduling and control methods. */
static PyMethodDef TrigBurstEndStream_methods[] =
{
    {"getServer", (PyCFunction)TrigBurstEndStream_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TrigBurstEndStream_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)TrigBurstEndStream_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)TrigBurstEndStream_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)TrigBurstEndStream_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)TrigBurstEndStream_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)TrigBurstEndStream_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)TrigBurstEndStream_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)TrigBurstEndStream_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python lifecycle, numeric slots and properties. */
static PyType_Slot TrigBurstEndStreamType_slots[] = {
    {Py_tp_dealloc, TrigBurstEndStream_dealloc},
    {Py_tp_doc, "TrigBurstEndStream objects. Reads a duration channel from a TrigBurster object."},
    {Py_tp_traverse, TrigBurstEndStream_traverse},
    {Py_tp_clear, TrigBurstEndStream_clear},
    {Py_tp_methods, TrigBurstEndStream_methods},
    {Py_tp_members, TrigBurstEndStream_members},
    {Py_tp_getset, TrigBurstEndStream_getset},
    {Py_tp_new, TrigBurstEndStream_new},
    {Py_nb_add, TrigBurstEndStream_add},
    {Py_nb_subtract, TrigBurstEndStream_sub},
    {Py_nb_multiply, TrigBurstEndStream_multiply},
    {Py_nb_true_divide, TrigBurstEndStream_div},
    {Py_nb_inplace_add, TrigBurstEndStream_inplace_add},
    {Py_nb_inplace_subtract, TrigBurstEndStream_inplace_sub},
    {Py_nb_inplace_multiply, TrigBurstEndStream_inplace_multiply},
    {Py_nb_inplace_true_divide, TrigBurstEndStream_inplace_div},
    {0, NULL}
};

/* Public extension identity. */
static PyType_Spec TrigBurstEndStreamType_spec =
{
    "_pyo.TrigBurstEndStream_base",
    sizeof(TrigBurstEndStream),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TrigBurstEndStreamType_slots
};

PyTypeObject *PyoCreateTrigBurstEndStreamType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TrigBurstEndStreamType_spec, NULL);
}
