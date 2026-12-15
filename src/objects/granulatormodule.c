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

#include <limits.h>

/* Translate native preparation and connection failures without committing Python references. */
static int granular_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid granular configuration, resource or control stream.");
    }

    return -1;
}

/* Preserve native integer limits without narrowing Python values. */
static int granular_int(PyObject *value, int *result)
{
    long long integer = PyLong_AsLongLong(value);
    if (PyErr_Occurred())
    {
        return -1;
    }

    if (integer < INT_MIN || integer > INT_MAX)
    {
        PyErr_SetString(PyExc_ValueError, "Granular integer is outside the native range.");

        return -1;
    }

    *result = (int)integer;

    return 0;
}

/* Python resource/source owners and concrete native Granulator state. */
typedef struct
{
    asig_audio_HEAD
    TableStream *table;
    TableStream *env;
    AsigParameter pitch;
    AsigParameter pos;
    AsigParameter dur;
    asig_granulator dsp;
} Granulator;

static void Granulator_compute(Granulator *self)
{
    asig_granulator_process(&self->dsp);
}

static int Granulator_traverse(Granulator *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->table);
    Py_VISIT(self->env);
    Py_VISIT(self->pitch.object);
    Py_VISIT(self->pitch.stream);
    Py_VISIT(self->pos.object);
    Py_VISIT(self->pos.stream);
    Py_VISIT(self->dur.object);
    Py_VISIT(self->dur.stream);

    return 0;
}

static int Granulator_clear(Granulator *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_granulator_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->table);
    Py_CLEAR(self->env);
    Asig_ClearParameter(&self->pitch);
    Asig_ClearParameter(&self->pos);
    Asig_ClearParameter(&self->dur);
    Py_CLEAR(self->server);

    return 0;
}

static void Granulator_dealloc(Granulator *self)
{
    pyo_GC_UNTRACK(self);
    Granulator_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Granulator_getServer(Granulator *self)
{
    GET_SERVER
}

static PyObject *Granulator_getStream(Granulator *self)
{
    GET_STREAM
}

static PyObject *Granulator_play(Granulator *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Granulator_stop(Granulator *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Granulator_setMul(Granulator *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Granulator_setAdd(Granulator *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Granulator_setDiv(Granulator *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Granulator_setSub(Granulator *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Granulator_multiply(Granulator *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Granulator_add(Granulator *self, PyObject *arg)
{
    ADD
}

static PyObject *Granulator_sub(Granulator *self, PyObject *arg)
{
    SUB
}

static PyObject *Granulator_div(Granulator *self, PyObject *arg)
{
    DIV
}

static PyObject *Granulator_inplace_multiply(Granulator *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Granulator_inplace_add(Granulator *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Granulator_inplace_sub(Granulator *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Granulator_inplace_div(Granulator *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Granulator_get_mul(Granulator *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Granulator_set_mul(Granulator *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Granulator_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Granulator_get_add(Granulator *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Granulator_set_add(Granulator *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Granulator_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Granulator_out(Granulator *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Granulator_apply_pitch(void *object, double value, const asig_stream *source)
{
    granular_error(asig_granulator_set_pitch(object, value, source));
}

static PyObject *Granulator_setPitch(Granulator *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->pitch, Granulator_apply_pitch, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Granulator_get_pitch(Granulator *self, void *closure)
{
    return Asig_GetParameter(&self->pitch, self->dsp.pitch);
}

static int Granulator_set_pitch(Granulator *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete pitch.");

        return -1;
    }

    PyObject *result = Granulator_setPitch(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Granulator_apply_pos(void *object, double value, const asig_stream *source)
{
    granular_error(asig_granulator_set_pos(object, value, source));
}

static PyObject *Granulator_setPos(Granulator *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->pos, Granulator_apply_pos, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Granulator_get_pos(Granulator *self, void *closure)
{
    return Asig_GetParameter(&self->pos, self->dsp.pos);
}

static int Granulator_set_pos(Granulator *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete pos.");

        return -1;
    }

    PyObject *result = Granulator_setPos(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Granulator_apply_dur(void *object, double value, const asig_stream *source)
{
    granular_error(asig_granulator_set_dur(object, value, source));
}

static PyObject *Granulator_setDur(Granulator *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->dur, Granulator_apply_dur, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Granulator_get_dur(Granulator *self, void *closure)
{
    return Asig_GetParameter(&self->dur, self->dsp.dur);
}

static int Granulator_set_dur(Granulator *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete dur.");

        return -1;
    }

    PyObject *result = Granulator_setDur(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Granulator_get_table(Granulator *self, void *closure)
{
    return Py_NewRef(self->table);
}

static int Granulator_set_table(Granulator *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete table.");

        return -1;
    }

    TableStream *replacement = Asig_GetTable(value);
    if (!replacement)
    {
        return -1;
    }

    if (granular_error(asig_granulator_set_table(&self->dsp, replacement->core)) < 0)
    {
        Py_DECREF(replacement);

        return -1;
    }

    Py_SETREF(self->table, replacement);

    return 0;
}

static PyObject *Granulator_setTable(Granulator *self, PyObject *arg)
{
    if (Granulator_set_table(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Granulator_getTable(Granulator *self)
{
    return Py_NewRef(self->table);
}

static PyObject *Granulator_get_env(Granulator *self, void *closure)
{
    return Py_NewRef(self->env);
}

static int Granulator_set_env(Granulator *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete env.");

        return -1;
    }

    TableStream *replacement = Asig_GetTable(value);
    if (!replacement)
    {
        return -1;
    }

    if (granular_error(asig_granulator_set_env(&self->dsp, replacement->core)) < 0)
    {
        Py_DECREF(replacement);

        return -1;
    }

    Py_SETREF(self->env, replacement);

    return 0;
}

static PyObject *Granulator_setEnv(Granulator *self, PyObject *arg)
{
    if (Granulator_set_env(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Granulator_getEnv(Granulator *self)
{
    return Py_NewRef(self->env);
}

static PyObject *Granulator_setGrains(Granulator *self, PyObject *arg)
{
    int value;
    if (granular_int(arg, &value) < 0 || granular_error(asig_granulator_set_grains(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Granulator_setBaseDur(Granulator *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || granular_error(asig_granulator_set_basedur(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Granulator_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *table = NULL;
    PyObject *env = NULL;
    PyObject *pitch = NULL;
    PyObject *pos = NULL;
    PyObject *dur = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    int grains = 8;
    asig_sample basedur = 0.1;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"table", "env", "pitch", "pos", "dur", "grains", "basedur", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        TYPE_OO_OOOIFOO,
        keywords,
        &table,
        &env,
        &pitch,
        &pos,
        &dur,
        &grains,
        &basedur,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Granulator *self = (Granulator *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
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

    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        PyErr_SetString(PyExc_RuntimeError, "Random state is unavailable.");
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_granulator_init_from_server(
        &self->dsp,
        server,
        self->table->core,
        self->env->core,
        grains,
        basedur,
        NULL,
        NULL
    );
    if (granular_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Granulator_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (pitch)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setPitch", pitch);
    }

    if (pos)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setPos", pos);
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
    if (Server_generateSeed((Server *)self->server, GRANULATOR_ID) < 0)
    {
        PyErr_SetString(PyExc_RuntimeError, "Cannot initialize granular random state.");
        Py_DECREF(self);

        return NULL;
    }

    self->dsp.random_state = &state->rand_seed;
    asig_granulator_restart(&self->dsp);

    return (PyObject *)self;
}

/* Native-backed properties and immutable binding identities for Granulator. */
static PyGetSetDef Granulator_getset[] = {
    {"table", (getter)Granulator_get_table, (setter)Granulator_set_table, NULL, NULL},
    {"env", (getter)Granulator_get_env, (setter)Granulator_set_env, NULL, NULL},
    {"pitch", (getter)Granulator_get_pitch, (setter)Granulator_set_pitch, NULL, NULL},
    {"pos", (getter)Granulator_get_pos, (setter)Granulator_set_pos, NULL, NULL},
    {"dur", (getter)Granulator_get_dur, (setter)Granulator_set_dur, NULL, NULL},
    {"mul", (getter)Granulator_get_mul, (setter)Granulator_set_mul, NULL, NULL},
    {"add", (getter)Granulator_get_add, (setter)Granulator_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Granulator. */
static PyMemberDef Granulator_members[] = {
    {"server", T_OBJECT_EX, offsetof(Granulator, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Granulator, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Granulator. */
static PyMethodDef Granulator_methods[] = {
    {"getServer", (PyCFunction)Granulator_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Granulator_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Granulator_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Granulator_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Granulator_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Granulator_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Granulator_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)Granulator_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)Granulator_setSub, METH_O, "setSub."},
    {"getTable", (PyCFunction)Granulator_getTable, METH_NOARGS, "getTable."},
    {"setTable", (PyCFunction)Granulator_setTable, METH_O, "setTable."},
    {"getEnv", (PyCFunction)Granulator_getEnv, METH_NOARGS, "getEnv."},
    {"setEnv", (PyCFunction)Granulator_setEnv, METH_O, "setEnv."},
    {"setPitch", (PyCFunction)Granulator_setPitch, METH_O, "setPitch."},
    {"setPos", (PyCFunction)Granulator_setPos, METH_O, "setPos."},
    {"setDur", (PyCFunction)Granulator_setDur, METH_O, "setDur."},
    {"setGrains", (PyCFunction)Granulator_setGrains, METH_O, "setGrains."},
    {"setBaseDur", (PyCFunction)Granulator_setBaseDur, METH_O, "setBaseDur."},
    {NULL}
};

/* Python heap type slots for Granulator. */
static PyType_Slot GranulatorType_slots[] = {
    {Py_tp_doc, "Granulator objects. Accumulation of multiples grains of sound."},
    {Py_tp_dealloc, Granulator_dealloc},
    {Py_tp_traverse, Granulator_traverse},
    {Py_tp_clear, Granulator_clear},
    {Py_tp_methods, Granulator_methods},
    {Py_tp_members, Granulator_members},
    {Py_tp_getset, Granulator_getset},
    {Py_tp_new, Granulator_new},
    {Py_nb_multiply, Granulator_multiply},
    {Py_nb_add, Granulator_add},
    {Py_nb_subtract, Granulator_sub},
    {Py_nb_true_divide, Granulator_div},
    {Py_nb_inplace_multiply, Granulator_inplace_multiply},
    {Py_nb_inplace_add, Granulator_inplace_add},
    {Py_nb_inplace_subtract, Granulator_inplace_sub},
    {Py_nb_inplace_true_divide, Granulator_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Granulator. */
static PyType_Spec GranulatorType_spec = {
    "_pyo.Granulator_base", sizeof(Granulator), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, GranulatorType_slots
};

PyTypeObject *PyoCreateGranulatorType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &GranulatorType_spec, NULL);
}

/* Python resource/source owners and concrete native Looper state. */
typedef struct
{
    asig_audio_HEAD
    TableStream *table;
    AsigParameter pitch;
    AsigParameter start;
    AsigParameter dur;
    AsigParameter xfade;
    TriggerStream *trig_stream;
    asig_looper dsp;
} Looper;

static void Looper_compute(Looper *self)
{
    asig_looper_process(&self->dsp);
}

static int Looper_traverse(Looper *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->trig_stream);
    Py_VISIT(self->table);
    Py_VISIT(self->pitch.object);
    Py_VISIT(self->pitch.stream);
    Py_VISIT(self->start.object);
    Py_VISIT(self->start.stream);
    Py_VISIT(self->dur.object);
    Py_VISIT(self->dur.stream);
    Py_VISIT(self->xfade.object);
    Py_VISIT(self->xfade.stream);

    return 0;
}

static int Looper_clear(Looper *self)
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

    Py_CLEAR(self->trig_stream);
    asig_looper_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->table);
    Asig_ClearParameter(&self->pitch);
    Asig_ClearParameter(&self->start);
    Asig_ClearParameter(&self->dur);
    Asig_ClearParameter(&self->xfade);
    Py_CLEAR(self->server);

    return 0;
}

static void Looper_dealloc(Looper *self)
{
    pyo_GC_UNTRACK(self);
    Looper_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Looper_getServer(Looper *self)
{
    GET_SERVER
}

static PyObject *Looper_getStream(Looper *self)
{
    GET_STREAM
}

static PyObject *Looper_play(Looper *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Looper_stop(Looper *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Looper_setMul(Looper *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Looper_setAdd(Looper *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Looper_setDiv(Looper *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Looper_setSub(Looper *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Looper_multiply(Looper *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Looper_add(Looper *self, PyObject *arg)
{
    ADD
}

static PyObject *Looper_sub(Looper *self, PyObject *arg)
{
    SUB
}

static PyObject *Looper_div(Looper *self, PyObject *arg)
{
    DIV
}

static PyObject *Looper_inplace_multiply(Looper *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Looper_inplace_add(Looper *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Looper_inplace_sub(Looper *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Looper_inplace_div(Looper *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Looper_get_mul(Looper *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Looper_set_mul(Looper *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Looper_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Looper_get_add(Looper *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Looper_set_add(Looper *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Looper_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Looper_out(Looper *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Looper_apply_pitch(void *object, double value, const asig_stream *source)
{
    granular_error(asig_looper_set_pitch(object, value, source));
}

static PyObject *Looper_setPitch(Looper *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->pitch, Looper_apply_pitch, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Looper_get_pitch(Looper *self, void *closure)
{
    return Asig_GetParameter(&self->pitch, self->dsp.pitch);
}

static int Looper_set_pitch(Looper *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete pitch.");

        return -1;
    }

    PyObject *result = Looper_setPitch(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Looper_apply_start(void *object, double value, const asig_stream *source)
{
    granular_error(asig_looper_set_start(object, value, source));
}

static PyObject *Looper_setStart(Looper *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->start, Looper_apply_start, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Looper_get_start(Looper *self, void *closure)
{
    return Asig_GetParameter(&self->start, self->dsp.start);
}

static int Looper_set_start(Looper *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete start.");

        return -1;
    }

    PyObject *result = Looper_setStart(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Looper_apply_dur(void *object, double value, const asig_stream *source)
{
    granular_error(asig_looper_set_dur(object, value, source));
}

static PyObject *Looper_setDur(Looper *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->dur, Looper_apply_dur, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Looper_get_dur(Looper *self, void *closure)
{
    return Asig_GetParameter(&self->dur, self->dsp.dur);
}

static int Looper_set_dur(Looper *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete dur.");

        return -1;
    }

    PyObject *result = Looper_setDur(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Looper_apply_xfade(void *object, double value, const asig_stream *source)
{
    granular_error(asig_looper_set_xfade(object, value, source));
}

static PyObject *Looper_setXfade(Looper *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->xfade, Looper_apply_xfade, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Looper_get_xfade(Looper *self, void *closure)
{
    return Asig_GetParameter(&self->xfade, self->dsp.xfade);
}

static int Looper_set_xfade(Looper *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete xfade.");

        return -1;
    }

    PyObject *result = Looper_setXfade(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Looper_get_table(Looper *self, void *closure)
{
    return Py_NewRef(self->table);
}

static int Looper_set_table(Looper *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete table.");

        return -1;
    }

    TableStream *replacement = Asig_GetTable(value);
    if (!replacement)
    {
        return -1;
    }

    if (granular_error(asig_looper_set_table(&self->dsp, replacement->core)) < 0)
    {
        Py_DECREF(replacement);

        return -1;
    }

    Py_SETREF(self->table, replacement);

    return 0;
}

static PyObject *Looper_setTable(Looper *self, PyObject *arg)
{
    if (Looper_set_table(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Looper_getTable(Looper *self)
{
    return Py_NewRef(self->table);
}

static PyObject *Looper_setStartFromLoop(Looper *self, PyObject *arg)
{
    int value;
    if (granular_int(arg, &value) < 0 || granular_error(asig_looper_set_startfromloop(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Looper_setXfadeShape(Looper *self, PyObject *arg)
{
    int value;
    if (granular_int(arg, &value) < 0 || granular_error(asig_looper_set_xfadeshape(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Looper_setMode(Looper *self, PyObject *arg)
{
    int value;
    if (granular_int(arg, &value) < 0 || granular_error(asig_looper_set_mode(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Looper_setInterp(Looper *self, PyObject *arg)
{
    PyObject *integer = PyNumber_Long(arg);
    if (!integer)
    {
        return NULL;
    }

    int value;
    int status = granular_int(integer, &value);
    Py_DECREF(integer);
    if (status < 0 || granular_error(asig_looper_set_interp(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Looper_setAutoSmooth(Looper *self, PyObject *arg)
{
    int value;
    if (granular_int(arg, &value) < 0 || granular_error(asig_looper_set_autosmooth(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Looper_appendFadeTime(Looper *self, PyObject *arg)
{
    int value;
    if (granular_int(arg, &value) < 0 || granular_error(asig_looper_set_appendfade(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Looper_fadeInSeconds(Looper *self, PyObject *arg)
{
    int value;
    if (granular_int(arg, &value) < 0 || granular_error(asig_looper_set_fadeinseconds(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Looper_reset(Looper *self)
{
    asig_looper_reset(&self->dsp);
    Py_RETURN_NONE;
}

static PyObject *Looper_loopnow(Looper *self)
{
    asig_looper_loopnow(&self->dsp);
    Py_RETURN_NONE;
}

static PyObject *Looper_getTriggerStream(Looper *self)
{
    if (!self->trig_stream)
    {
        PyErr_SetString(PyExc_RuntimeError, "Trigger stream is unavailable.");

        return NULL;
    }

    if (!self->trig_stream->owner)
    {
        self->trig_stream->owner = Py_NewRef((PyObject *)self);
    }

    return Py_NewRef(self->trig_stream);
}

static PyObject *Looper_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *table = NULL;
    PyObject *pitch = NULL;
    PyObject *start = NULL;
    PyObject *dur = NULL;
    PyObject *xfade = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    int mode = 1;
    int xfadeshape = 0;
    int startfromloop = 0;
    int interp = 2;
    int autosmooth = 0;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"table", "pitch", "start", "dur", "xfade", "mode", "xfadeshape", "startfromloop", "interp", "autosmooth", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOOiiiiiOO",
        keywords,
        &table,
        &pitch,
        &start,
        &dur,
        &xfade,
        &mode,
        &xfadeshape,
        &startfromloop,
        &interp,
        &autosmooth,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Looper *self = (Looper *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->table = Asig_GetTable(table);
    if (!self->table)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_looper_init_from_server(
        &self->dsp,
        server,
        self->table->core,
        mode,
        xfadeshape,
        startfromloop,
        interp,
        autosmooth,
        NULL
    );
    if (granular_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Looper_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PyTypeObject *trigger_type = PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM);
    self->trig_stream = (TriggerStream *)trigger_type->tp_alloc(trigger_type, 0);
    if (!self->trig_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->trig_stream->data = self->dsp.triggers;
    if (pitch)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setPitch", pitch);
    }

    if (start)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setStart", start);
    }

    if (dur)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDur", dur);
    }

    if (xfade)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setXfade", xfade);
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

/* Native-backed properties and immutable binding identities for Looper. */
static PyGetSetDef Looper_getset[] = {
    {"table", (getter)Looper_get_table, (setter)Looper_set_table, NULL, NULL},
    {"pitch", (getter)Looper_get_pitch, (setter)Looper_set_pitch, NULL, NULL},
    {"start", (getter)Looper_get_start, (setter)Looper_set_start, NULL, NULL},
    {"dur", (getter)Looper_get_dur, (setter)Looper_set_dur, NULL, NULL},
    {"xfade", (getter)Looper_get_xfade, (setter)Looper_set_xfade, NULL, NULL},
    {"mul", (getter)Looper_get_mul, (setter)Looper_set_mul, NULL, NULL},
    {"add", (getter)Looper_get_add, (setter)Looper_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Looper. */
static PyMemberDef Looper_members[] = {
    {"server", T_OBJECT_EX, offsetof(Looper, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Looper, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Looper. */
static PyMethodDef Looper_methods[] = {
    {"getServer", (PyCFunction)Looper_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Looper_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Looper_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Looper_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Looper_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Looper_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Looper_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)Looper_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)Looper_setSub, METH_O, "setSub."},
    {"getTable", (PyCFunction)Looper_getTable, METH_NOARGS, "getTable."},
    {"setTable", (PyCFunction)Looper_setTable, METH_O, "setTable."},
    {"setPitch", (PyCFunction)Looper_setPitch, METH_O, "setPitch."},
    {"setStart", (PyCFunction)Looper_setStart, METH_O, "setStart."},
    {"setDur", (PyCFunction)Looper_setDur, METH_O, "setDur."},
    {"setXfade", (PyCFunction)Looper_setXfade, METH_O, "setXfade."},
    {"setStartFromLoop", (PyCFunction)Looper_setStartFromLoop, METH_O, "setStartFromLoop."},
    {"setXfadeShape", (PyCFunction)Looper_setXfadeShape, METH_O, "setXfadeShape."},
    {"setMode", (PyCFunction)Looper_setMode, METH_O, "setMode."},
    {"setInterp", (PyCFunction)Looper_setInterp, METH_O, "setInterp."},
    {"setAutoSmooth", (PyCFunction)Looper_setAutoSmooth, METH_O, "setAutoSmooth."},
    {"appendFadeTime", (PyCFunction)Looper_appendFadeTime, METH_O, "appendFadeTime."},
    {"fadeInSeconds", (PyCFunction)Looper_fadeInSeconds, METH_O, "fadeInSeconds."},
    {"reset", (PyCFunction)Looper_reset, METH_NOARGS, "reset."},
    {"loopnow", (PyCFunction)Looper_loopnow, METH_NOARGS, "loopnow."},
    {"_getTriggerStream", (PyCFunction)Looper_getTriggerStream, METH_NOARGS, "_getTriggerStream."},
    {NULL}
};

/* Python heap type slots for Looper. */
static PyType_Slot LooperType_slots[] = {
    {Py_tp_doc, "Looper objects. Sound looper with crossfade."},
    {Py_tp_dealloc, Looper_dealloc},
    {Py_tp_traverse, Looper_traverse},
    {Py_tp_clear, Looper_clear},
    {Py_tp_methods, Looper_methods},
    {Py_tp_members, Looper_members},
    {Py_tp_getset, Looper_getset},
    {Py_tp_new, Looper_new},
    {Py_nb_multiply, Looper_multiply},
    {Py_nb_add, Looper_add},
    {Py_nb_subtract, Looper_sub},
    {Py_nb_true_divide, Looper_div},
    {Py_nb_inplace_multiply, Looper_inplace_multiply},
    {Py_nb_inplace_add, Looper_inplace_add},
    {Py_nb_inplace_subtract, Looper_inplace_sub},
    {Py_nb_inplace_true_divide, Looper_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Looper. */
static PyType_Spec LooperType_spec = {
    "_pyo.Looper_base", sizeof(Looper), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, LooperType_slots
};

PyTypeObject *PyoCreateLooperType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &LooperType_spec, NULL);
}

/* Python resource/source owners and concrete native Granule state. */
typedef struct
{
    asig_audio_HEAD
    TableStream *table;
    TableStream *env;
    AsigParameter dens;
    AsigParameter pitch;
    AsigParameter pos;
    AsigParameter dur;
    asig_granule dsp;
} Granule;

static void Granule_compute(Granule *self)
{
    asig_granule_process(&self->dsp);
}

static int Granule_traverse(Granule *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->table);
    Py_VISIT(self->env);
    Py_VISIT(self->dens.object);
    Py_VISIT(self->dens.stream);
    Py_VISIT(self->pitch.object);
    Py_VISIT(self->pitch.stream);
    Py_VISIT(self->pos.object);
    Py_VISIT(self->pos.stream);
    Py_VISIT(self->dur.object);
    Py_VISIT(self->dur.stream);

    return 0;
}

static int Granule_clear(Granule *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_granule_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->table);
    Py_CLEAR(self->env);
    Asig_ClearParameter(&self->dens);
    Asig_ClearParameter(&self->pitch);
    Asig_ClearParameter(&self->pos);
    Asig_ClearParameter(&self->dur);
    Py_CLEAR(self->server);

    return 0;
}

static void Granule_dealloc(Granule *self)
{
    pyo_GC_UNTRACK(self);
    Granule_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Granule_getServer(Granule *self)
{
    GET_SERVER
}

static PyObject *Granule_getStream(Granule *self)
{
    GET_STREAM
}

static PyObject *Granule_play(Granule *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Granule_stop(Granule *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Granule_setMul(Granule *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Granule_setAdd(Granule *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Granule_setDiv(Granule *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Granule_setSub(Granule *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Granule_multiply(Granule *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Granule_add(Granule *self, PyObject *arg)
{
    ADD
}

static PyObject *Granule_sub(Granule *self, PyObject *arg)
{
    SUB
}

static PyObject *Granule_div(Granule *self, PyObject *arg)
{
    DIV
}

static PyObject *Granule_inplace_multiply(Granule *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Granule_inplace_add(Granule *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Granule_inplace_sub(Granule *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Granule_inplace_div(Granule *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Granule_get_mul(Granule *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Granule_set_mul(Granule *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Granule_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Granule_get_add(Granule *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Granule_set_add(Granule *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Granule_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Granule_out(Granule *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Granule_apply_dens(void *object, double value, const asig_stream *source)
{
    granular_error(asig_granule_set_dens(object, value, source));
}

static PyObject *Granule_setDens(Granule *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->dens, Granule_apply_dens, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Granule_get_dens(Granule *self, void *closure)
{
    return Asig_GetParameter(&self->dens, self->dsp.dens);
}

static int Granule_set_dens(Granule *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete dens.");

        return -1;
    }

    PyObject *result = Granule_setDens(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Granule_apply_pitch(void *object, double value, const asig_stream *source)
{
    granular_error(asig_granule_set_pitch(object, value, source));
}

static PyObject *Granule_setPitch(Granule *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->pitch, Granule_apply_pitch, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Granule_get_pitch(Granule *self, void *closure)
{
    return Asig_GetParameter(&self->pitch, self->dsp.pitch);
}

static int Granule_set_pitch(Granule *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete pitch.");

        return -1;
    }

    PyObject *result = Granule_setPitch(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Granule_apply_pos(void *object, double value, const asig_stream *source)
{
    granular_error(asig_granule_set_pos(object, value, source));
}

static PyObject *Granule_setPos(Granule *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->pos, Granule_apply_pos, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Granule_get_pos(Granule *self, void *closure)
{
    return Asig_GetParameter(&self->pos, self->dsp.pos);
}

static int Granule_set_pos(Granule *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete pos.");

        return -1;
    }

    PyObject *result = Granule_setPos(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Granule_apply_dur(void *object, double value, const asig_stream *source)
{
    granular_error(asig_granule_set_dur(object, value, source));
}

static PyObject *Granule_setDur(Granule *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->dur, Granule_apply_dur, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Granule_get_dur(Granule *self, void *closure)
{
    return Asig_GetParameter(&self->dur, self->dsp.dur);
}

static int Granule_set_dur(Granule *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete dur.");

        return -1;
    }

    PyObject *result = Granule_setDur(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Granule_get_table(Granule *self, void *closure)
{
    return Py_NewRef(self->table);
}

static int Granule_set_table(Granule *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete table.");

        return -1;
    }

    TableStream *replacement = Asig_GetTable(value);
    if (!replacement)
    {
        return -1;
    }

    if (granular_error(asig_granule_set_table(&self->dsp, replacement->core)) < 0)
    {
        Py_DECREF(replacement);

        return -1;
    }

    Py_SETREF(self->table, replacement);

    return 0;
}

static PyObject *Granule_setTable(Granule *self, PyObject *arg)
{
    if (Granule_set_table(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Granule_getTable(Granule *self)
{
    return Py_NewRef(self->table);
}

static PyObject *Granule_get_env(Granule *self, void *closure)
{
    return Py_NewRef(self->env);
}

static int Granule_set_env(Granule *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete env.");

        return -1;
    }

    TableStream *replacement = Asig_GetTable(value);
    if (!replacement)
    {
        return -1;
    }

    if (granular_error(asig_granule_set_env(&self->dsp, replacement->core)) < 0)
    {
        Py_DECREF(replacement);

        return -1;
    }

    Py_SETREF(self->env, replacement);

    return 0;
}

static PyObject *Granule_setEnv(Granule *self, PyObject *arg)
{
    if (Granule_set_env(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Granule_getEnv(Granule *self)
{
    return Py_NewRef(self->env);
}

static PyObject *Granule_setSync(Granule *self, PyObject *arg)
{
    int value;
    if (granular_int(arg, &value) < 0)
    {
        return NULL;
    }

    asig_granule_set_sync(&self->dsp, value);
    Py_RETURN_NONE;
}

static PyObject *Granule_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *table = NULL;
    PyObject *env = NULL;
    PyObject *dens = NULL;
    PyObject *pitch = NULL;
    PyObject *pos = NULL;
    PyObject *dur = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"table", "env", "dens", "pitch", "pos", "dur", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO|OOOOOO",
        keywords,
        &table,
        &env,
        &dens,
        &pitch,
        &pos,
        &dur,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Granule *self = (Granule *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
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

    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        PyErr_SetString(PyExc_RuntimeError, "Random state is unavailable.");
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_granule_init_from_server(
        &self->dsp,
        server,
        self->table->core,
        self->env->core,
        &state->rand_seed,
        NULL
    );
    if (granular_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Granule_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (dens)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDens", dens);
    }

    if (pitch)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setPitch", pitch);
    }

    if (pos)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setPos", pos);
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
    if (Server_generateSeed((Server *)self->server, GRANULE_ID) < 0)
    {
        PyErr_SetString(PyExc_RuntimeError, "Cannot initialize granular random state.");
        Py_DECREF(self);

        return NULL;
    }

    return (PyObject *)self;
}

/* Native-backed properties and immutable binding identities for Granule. */
static PyGetSetDef Granule_getset[] = {
    {"table", (getter)Granule_get_table, (setter)Granule_set_table, NULL, NULL},
    {"env", (getter)Granule_get_env, (setter)Granule_set_env, NULL, NULL},
    {"dens", (getter)Granule_get_dens, (setter)Granule_set_dens, NULL, NULL},
    {"pitch", (getter)Granule_get_pitch, (setter)Granule_set_pitch, NULL, NULL},
    {"pos", (getter)Granule_get_pos, (setter)Granule_set_pos, NULL, NULL},
    {"dur", (getter)Granule_get_dur, (setter)Granule_set_dur, NULL, NULL},
    {"mul", (getter)Granule_get_mul, (setter)Granule_set_mul, NULL, NULL},
    {"add", (getter)Granule_get_add, (setter)Granule_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Granule. */
static PyMemberDef Granule_members[] = {
    {"server", T_OBJECT_EX, offsetof(Granule, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Granule, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Granule. */
static PyMethodDef Granule_methods[] = {
    {"getServer", (PyCFunction)Granule_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Granule_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Granule_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Granule_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)Granule_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)Granule_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)Granule_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)Granule_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)Granule_setSub, METH_O, "setSub."},
    {"getTable", (PyCFunction)Granule_getTable, METH_NOARGS, "getTable."},
    {"setTable", (PyCFunction)Granule_setTable, METH_O, "setTable."},
    {"getEnv", (PyCFunction)Granule_getEnv, METH_NOARGS, "getEnv."},
    {"setEnv", (PyCFunction)Granule_setEnv, METH_O, "setEnv."},
    {"setDens", (PyCFunction)Granule_setDens, METH_O, "setDens."},
    {"setPitch", (PyCFunction)Granule_setPitch, METH_O, "setPitch."},
    {"setPos", (PyCFunction)Granule_setPos, METH_O, "setPos."},
    {"setDur", (PyCFunction)Granule_setDur, METH_O, "setDur."},
    {"setSync", (PyCFunction)Granule_setSync, METH_O, "setSync."},
    {NULL}
};

/* Python heap type slots for Granule. */
static PyType_Slot GranuleType_slots[] = {
    {Py_tp_doc, "Granule objects. Accumulation of multiples grains of sound."},
    {Py_tp_dealloc, Granule_dealloc},
    {Py_tp_traverse, Granule_traverse},
    {Py_tp_clear, Granule_clear},
    {Py_tp_methods, Granule_methods},
    {Py_tp_members, Granule_members},
    {Py_tp_getset, Granule_getset},
    {Py_tp_new, Granule_new},
    {Py_nb_multiply, Granule_multiply},
    {Py_nb_add, Granule_add},
    {Py_nb_subtract, Granule_sub},
    {Py_nb_true_divide, Granule_div},
    {Py_nb_inplace_multiply, Granule_inplace_multiply},
    {Py_nb_inplace_add, Granule_inplace_add},
    {Py_nb_inplace_subtract, Granule_inplace_sub},
    {Py_nb_inplace_true_divide, Granule_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Granule. */
static PyType_Spec GranuleType_spec = {
    "_pyo.Granule_base", sizeof(Granule), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, GranuleType_slots
};

PyTypeObject *PyoCreateGranuleType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &GranuleType_spec, NULL);
}

/* Python resource/source owners and concrete native MainParticle state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    TableStream *table;
    TableStream *env;
    AsigParameter dens;
    AsigParameter pitch;
    AsigParameter pos;
    AsigParameter dur;
    AsigParameter dev;
    AsigParameter pan;
    asig_particle dsp;
} MainParticle;

static void MainParticle_compute(MainParticle *self)
{
    asig_particle_process(&self->dsp);
}

static int MainParticle_traverse(MainParticle *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->table);
    Py_VISIT(self->env);
    Py_VISIT(self->dens.object);
    Py_VISIT(self->dens.stream);
    Py_VISIT(self->pitch.object);
    Py_VISIT(self->pitch.stream);
    Py_VISIT(self->pos.object);
    Py_VISIT(self->pos.stream);
    Py_VISIT(self->dur.object);
    Py_VISIT(self->dur.stream);
    Py_VISIT(self->dev.object);
    Py_VISIT(self->dev.stream);
    Py_VISIT(self->pan.object);
    Py_VISIT(self->pan.stream);

    return 0;
}

static int MainParticle_clear(MainParticle *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_particle_destroy(&self->dsp);
    Py_CLEAR(self->table);
    Py_CLEAR(self->env);
    Asig_ClearParameter(&self->dens);
    Asig_ClearParameter(&self->pitch);
    Asig_ClearParameter(&self->pos);
    Asig_ClearParameter(&self->dur);
    Asig_ClearParameter(&self->dev);
    Asig_ClearParameter(&self->pan);
    Py_CLEAR(self->server);

    return 0;
}

static void MainParticle_dealloc(MainParticle *self)
{
    pyo_GC_UNTRACK(self);
    MainParticle_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *MainParticle_play(MainParticle *self, PyObject *args, PyObject *kwds)
{
    return Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );
}

static PyObject *MainParticle_stop(MainParticle *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *MainParticle_getServer(MainParticle *self)
{
    GET_SERVER
}

static PyObject *MainParticle_getStream(MainParticle *self)
{
    GET_STREAM
}

static void MainParticle_apply_dens(void *object, double value, const asig_stream *source)
{
    granular_error(asig_particle_set_dens(object, value, source));
}

static PyObject *MainParticle_setDens(MainParticle *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->dens, MainParticle_apply_dens, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *MainParticle_get_dens(MainParticle *self, void *closure)
{
    return Asig_GetParameter(&self->dens, self->dsp.dens);
}

static int MainParticle_set_dens(MainParticle *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete dens.");

        return -1;
    }

    PyObject *result = MainParticle_setDens(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void MainParticle_apply_pitch(void *object, double value, const asig_stream *source)
{
    granular_error(asig_particle_set_pitch(object, value, source));
}

static PyObject *MainParticle_setPitch(MainParticle *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->pitch, MainParticle_apply_pitch, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *MainParticle_get_pitch(MainParticle *self, void *closure)
{
    return Asig_GetParameter(&self->pitch, self->dsp.pitch);
}

static int MainParticle_set_pitch(MainParticle *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete pitch.");

        return -1;
    }

    PyObject *result = MainParticle_setPitch(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void MainParticle_apply_pos(void *object, double value, const asig_stream *source)
{
    granular_error(asig_particle_set_pos(object, value, source));
}

static PyObject *MainParticle_setPos(MainParticle *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->pos, MainParticle_apply_pos, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *MainParticle_get_pos(MainParticle *self, void *closure)
{
    return Asig_GetParameter(&self->pos, self->dsp.pos);
}

static int MainParticle_set_pos(MainParticle *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete pos.");

        return -1;
    }

    PyObject *result = MainParticle_setPos(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void MainParticle_apply_dur(void *object, double value, const asig_stream *source)
{
    granular_error(asig_particle_set_dur(object, value, source));
}

static PyObject *MainParticle_setDur(MainParticle *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->dur, MainParticle_apply_dur, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *MainParticle_get_dur(MainParticle *self, void *closure)
{
    return Asig_GetParameter(&self->dur, self->dsp.dur);
}

static int MainParticle_set_dur(MainParticle *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete dur.");

        return -1;
    }

    PyObject *result = MainParticle_setDur(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void MainParticle_apply_dev(void *object, double value, const asig_stream *source)
{
    granular_error(asig_particle_set_dev(object, value, source));
}

static PyObject *MainParticle_setDev(MainParticle *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->dev, MainParticle_apply_dev, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *MainParticle_get_dev(MainParticle *self, void *closure)
{
    return Asig_GetParameter(&self->dev, self->dsp.dev);
}

static int MainParticle_set_dev(MainParticle *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete dev.");

        return -1;
    }

    PyObject *result = MainParticle_setDev(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void MainParticle_apply_pan(void *object, double value, const asig_stream *source)
{
    granular_error(asig_particle_set_pan(object, value, source));
}

static PyObject *MainParticle_setPan(MainParticle *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->pan, MainParticle_apply_pan, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *MainParticle_get_pan(MainParticle *self, void *closure)
{
    return Asig_GetParameter(&self->pan, self->dsp.pan);
}

static int MainParticle_set_pan(MainParticle *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete pan.");

        return -1;
    }

    PyObject *result = MainParticle_setPan(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MainParticle_get_table(MainParticle *self, void *closure)
{
    return Py_NewRef(self->table);
}

static int MainParticle_set_table(MainParticle *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete table.");

        return -1;
    }

    TableStream *replacement = Asig_GetTable(value);
    if (!replacement)
    {
        return -1;
    }

    if (granular_error(asig_particle_set_table(&self->dsp, replacement->core)) < 0)
    {
        Py_DECREF(replacement);

        return -1;
    }

    Py_SETREF(self->table, replacement);

    return 0;
}

static PyObject *MainParticle_setTable(MainParticle *self, PyObject *arg)
{
    if (MainParticle_set_table(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MainParticle_getTable(MainParticle *self)
{
    return Py_NewRef(self->table);
}

static PyObject *MainParticle_get_env(MainParticle *self, void *closure)
{
    return Py_NewRef(self->env);
}

static int MainParticle_set_env(MainParticle *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete env.");

        return -1;
    }

    TableStream *replacement = Asig_GetTable(value);
    if (!replacement)
    {
        return -1;
    }

    if (granular_error(asig_particle_set_env(&self->dsp, replacement->core)) < 0)
    {
        Py_DECREF(replacement);

        return -1;
    }

    Py_SETREF(self->env, replacement);

    return 0;
}

static PyObject *MainParticle_setEnv(MainParticle *self, PyObject *arg)
{
    if (MainParticle_set_env(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MainParticle_getEnv(MainParticle *self)
{
    return Py_NewRef(self->env);
}

static PyObject *MainParticle_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *table = NULL;
    PyObject *env = NULL;
    PyObject *dens = NULL;
    PyObject *pitch = NULL;
    PyObject *pos = NULL;
    PyObject *dur = NULL;
    PyObject *dev = NULL;
    PyObject *pan = NULL;
    int channels = 1;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"table", "env", "dens", "pitch", "pos", "dur", "dev", "pan", "chnls", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO|OOOOOOi",
        keywords,
        &table,
        &env,
        &dens,
        &pitch,
        &pos,
        &dur,
        &dev,
        &pan,
        &channels
    ))
    {
        return NULL;
    }

    if (channels < 1)
    {
        channels = 1;
    }

    MainParticle *self = (MainParticle *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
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

    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        PyErr_SetString(PyExc_RuntimeError, "Random state is unavailable.");
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_particle_init_from_server(
        &self->dsp,
        server,
        self->table->core,
        self->env->core,
        channels,
        &state->rand_seed,
        NULL
    );
    if (granular_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MainParticle_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (dens)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDens", dens);
    }

    if (pitch)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setPitch", pitch);
    }

    if (pos)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setPos", pos);
    }

    if (dur)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDur", dur);
    }

    if (dev)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDev", dev);
    }

    if (pan)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setPan", pan);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    if (Server_generateSeed((Server *)self->server, MAINPARTICLE_ID) < 0)
    {
        PyErr_SetString(PyExc_RuntimeError, "Cannot initialize granular random state.");
        Py_DECREF(self);

        return NULL;
    }

    return (PyObject *)self;
}

/* Native-backed properties and immutable binding identities for MainParticle. */
static PyGetSetDef MainParticle_getset[] = {
    {"table", (getter)MainParticle_get_table, (setter)MainParticle_set_table, NULL, NULL},
    {"env", (getter)MainParticle_get_env, (setter)MainParticle_set_env, NULL, NULL},
    {"dens", (getter)MainParticle_get_dens, (setter)MainParticle_set_dens, NULL, NULL},
    {"pitch", (getter)MainParticle_get_pitch, (setter)MainParticle_set_pitch, NULL, NULL},
    {"pos", (getter)MainParticle_get_pos, (setter)MainParticle_set_pos, NULL, NULL},
    {"dur", (getter)MainParticle_get_dur, (setter)MainParticle_set_dur, NULL, NULL},
    {"dev", (getter)MainParticle_get_dev, (setter)MainParticle_set_dev, NULL, NULL},
    {"pan", (getter)MainParticle_get_pan, (setter)MainParticle_set_pan, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for MainParticle. */
static PyMemberDef MainParticle_members[] = {
    {"server", T_OBJECT_EX, offsetof(MainParticle, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(MainParticle, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for MainParticle. */
static PyMethodDef MainParticle_methods[] = {
    {"getServer", (PyCFunction)MainParticle_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)MainParticle_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)MainParticle_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)MainParticle_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"getTable", (PyCFunction)MainParticle_getTable, METH_NOARGS, "getTable."},
    {"setTable", (PyCFunction)MainParticle_setTable, METH_O, "setTable."},
    {"getEnv", (PyCFunction)MainParticle_getEnv, METH_NOARGS, "getEnv."},
    {"setEnv", (PyCFunction)MainParticle_setEnv, METH_O, "setEnv."},
    {"setDens", (PyCFunction)MainParticle_setDens, METH_O, "setDens."},
    {"setPitch", (PyCFunction)MainParticle_setPitch, METH_O, "setPitch."},
    {"setPos", (PyCFunction)MainParticle_setPos, METH_O, "setPos."},
    {"setDur", (PyCFunction)MainParticle_setDur, METH_O, "setDur."},
    {"setDev", (PyCFunction)MainParticle_setDev, METH_O, "setDev."},
    {"setPan", (PyCFunction)MainParticle_setPan, METH_O, "setPan."},
    {NULL}
};

/* Python heap type slots for MainParticle. */
static PyType_Slot MainParticleType_slots[] = {
    {Py_tp_doc, "MainParticle objects. Accumulation of multiples grains of sound."},
    {Py_tp_dealloc, MainParticle_dealloc},
    {Py_tp_traverse, MainParticle_traverse},
    {Py_tp_clear, MainParticle_clear},
    {Py_tp_methods, MainParticle_methods},
    {Py_tp_members, MainParticle_members},
    {Py_tp_getset, MainParticle_getset},
    {Py_tp_new, MainParticle_new},
    {0, NULL}
};

/* Python heap type specification for MainParticle. */
static PyType_Spec MainParticleType_spec = {
    "_pyo.MainParticle_base", sizeof(MainParticle), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, MainParticleType_slots
};

PyTypeObject *PyoCreateMainParticleType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MainParticleType_spec, NULL);
}

/* Python resource/source owners and concrete native MainParticle2 state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    TableStream *table;
    TableStream *env;
    AsigParameter dens;
    AsigParameter pitch;
    AsigParameter pos;
    AsigParameter dur;
    AsigParameter dev;
    AsigParameter pan;
    AsigParameter filterq;
    AsigParameter filtertype;
    AsigParameter filterfreq;
    asig_particle2 dsp;
} MainParticle2;

static void MainParticle2_compute(MainParticle2 *self)
{
    asig_particle2_process(&self->dsp);
}

static int MainParticle2_traverse(MainParticle2 *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->table);
    Py_VISIT(self->env);
    Py_VISIT(self->dens.object);
    Py_VISIT(self->dens.stream);
    Py_VISIT(self->pitch.object);
    Py_VISIT(self->pitch.stream);
    Py_VISIT(self->pos.object);
    Py_VISIT(self->pos.stream);
    Py_VISIT(self->dur.object);
    Py_VISIT(self->dur.stream);
    Py_VISIT(self->dev.object);
    Py_VISIT(self->dev.stream);
    Py_VISIT(self->pan.object);
    Py_VISIT(self->pan.stream);
    Py_VISIT(self->filterq.object);
    Py_VISIT(self->filterq.stream);
    Py_VISIT(self->filtertype.object);
    Py_VISIT(self->filtertype.stream);
    Py_VISIT(self->filterfreq.object);
    Py_VISIT(self->filterfreq.stream);

    return 0;
}

static int MainParticle2_clear(MainParticle2 *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_particle2_destroy(&self->dsp);
    Py_CLEAR(self->table);
    Py_CLEAR(self->env);
    Asig_ClearParameter(&self->dens);
    Asig_ClearParameter(&self->pitch);
    Asig_ClearParameter(&self->pos);
    Asig_ClearParameter(&self->dur);
    Asig_ClearParameter(&self->dev);
    Asig_ClearParameter(&self->pan);
    Asig_ClearParameter(&self->filterq);
    Asig_ClearParameter(&self->filtertype);
    Asig_ClearParameter(&self->filterfreq);
    Py_CLEAR(self->server);

    return 0;
}

static void MainParticle2_dealloc(MainParticle2 *self)
{
    pyo_GC_UNTRACK(self);
    MainParticle2_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *MainParticle2_play(MainParticle2 *self, PyObject *args, PyObject *kwds)
{
    return Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );
}

static PyObject *MainParticle2_stop(MainParticle2 *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *MainParticle2_getServer(MainParticle2 *self)
{
    GET_SERVER
}

static PyObject *MainParticle2_getStream(MainParticle2 *self)
{
    GET_STREAM
}

static void MainParticle2_apply_dens(void *object, double value, const asig_stream *source)
{
    granular_error(asig_particle2_set_dens(object, value, source));
}

static PyObject *MainParticle2_setDens(MainParticle2 *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->dens, MainParticle2_apply_dens, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *MainParticle2_get_dens(MainParticle2 *self, void *closure)
{
    return Asig_GetParameter(&self->dens, self->dsp.dens);
}

static int MainParticle2_set_dens(MainParticle2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete dens.");

        return -1;
    }

    PyObject *result = MainParticle2_setDens(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void MainParticle2_apply_pitch(void *object, double value, const asig_stream *source)
{
    granular_error(asig_particle2_set_pitch(object, value, source));
}

static PyObject *MainParticle2_setPitch(MainParticle2 *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->pitch, MainParticle2_apply_pitch, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *MainParticle2_get_pitch(MainParticle2 *self, void *closure)
{
    return Asig_GetParameter(&self->pitch, self->dsp.pitch);
}

static int MainParticle2_set_pitch(MainParticle2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete pitch.");

        return -1;
    }

    PyObject *result = MainParticle2_setPitch(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void MainParticle2_apply_pos(void *object, double value, const asig_stream *source)
{
    granular_error(asig_particle2_set_pos(object, value, source));
}

static PyObject *MainParticle2_setPos(MainParticle2 *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->pos, MainParticle2_apply_pos, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *MainParticle2_get_pos(MainParticle2 *self, void *closure)
{
    return Asig_GetParameter(&self->pos, self->dsp.pos);
}

static int MainParticle2_set_pos(MainParticle2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete pos.");

        return -1;
    }

    PyObject *result = MainParticle2_setPos(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void MainParticle2_apply_dur(void *object, double value, const asig_stream *source)
{
    granular_error(asig_particle2_set_dur(object, value, source));
}

static PyObject *MainParticle2_setDur(MainParticle2 *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->dur, MainParticle2_apply_dur, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *MainParticle2_get_dur(MainParticle2 *self, void *closure)
{
    return Asig_GetParameter(&self->dur, self->dsp.dur);
}

static int MainParticle2_set_dur(MainParticle2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete dur.");

        return -1;
    }

    PyObject *result = MainParticle2_setDur(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void MainParticle2_apply_dev(void *object, double value, const asig_stream *source)
{
    granular_error(asig_particle2_set_dev(object, value, source));
}

static PyObject *MainParticle2_setDev(MainParticle2 *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->dev, MainParticle2_apply_dev, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *MainParticle2_get_dev(MainParticle2 *self, void *closure)
{
    return Asig_GetParameter(&self->dev, self->dsp.dev);
}

static int MainParticle2_set_dev(MainParticle2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete dev.");

        return -1;
    }

    PyObject *result = MainParticle2_setDev(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void MainParticle2_apply_pan(void *object, double value, const asig_stream *source)
{
    granular_error(asig_particle2_set_pan(object, value, source));
}

static PyObject *MainParticle2_setPan(MainParticle2 *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->pan, MainParticle2_apply_pan, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *MainParticle2_get_pan(MainParticle2 *self, void *closure)
{
    return Asig_GetParameter(&self->pan, self->dsp.pan);
}

static int MainParticle2_set_pan(MainParticle2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete pan.");

        return -1;
    }

    PyObject *result = MainParticle2_setPan(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void MainParticle2_apply_filterq(void *object, double value, const asig_stream *source)
{
    granular_error(asig_particle2_set_filterq(object, value, source));
}

static PyObject *MainParticle2_setFilterq(MainParticle2 *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->filterq, MainParticle2_apply_filterq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *MainParticle2_get_filterq(MainParticle2 *self, void *closure)
{
    return Asig_GetParameter(&self->filterq, self->dsp.filterq);
}

static int MainParticle2_set_filterq(MainParticle2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete filterq.");

        return -1;
    }

    PyObject *result = MainParticle2_setFilterq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void MainParticle2_apply_filtertype(void *object, double value, const asig_stream *source)
{
    granular_error(asig_particle2_set_filtertype(object, value, source));
}

static PyObject *MainParticle2_setFiltertype(MainParticle2 *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->filtertype, MainParticle2_apply_filtertype, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *MainParticle2_get_filtertype(MainParticle2 *self, void *closure)
{
    return Asig_GetParameter(&self->filtertype, self->dsp.filtertype);
}

static int MainParticle2_set_filtertype(MainParticle2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete filtertype.");

        return -1;
    }

    PyObject *result = MainParticle2_setFiltertype(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void MainParticle2_apply_filterfreq(void *object, double value, const asig_stream *source)
{
    granular_error(asig_particle2_set_filterfreq(object, value, source));
}

static PyObject *MainParticle2_setFilterfreq(MainParticle2 *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->filterfreq, MainParticle2_apply_filterfreq, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *MainParticle2_get_filterfreq(MainParticle2 *self, void *closure)
{
    return Asig_GetParameter(&self->filterfreq, self->dsp.filterfreq);
}

static int MainParticle2_set_filterfreq(MainParticle2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete filterfreq.");

        return -1;
    }

    PyObject *result = MainParticle2_setFilterfreq(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MainParticle2_get_table(MainParticle2 *self, void *closure)
{
    return Py_NewRef(self->table);
}

static int MainParticle2_set_table(MainParticle2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete table.");

        return -1;
    }

    TableStream *replacement = Asig_GetTable(value);
    if (!replacement)
    {
        return -1;
    }

    if (granular_error(asig_particle2_set_table(&self->dsp, replacement->core)) < 0)
    {
        Py_DECREF(replacement);

        return -1;
    }

    Py_SETREF(self->table, replacement);

    return 0;
}

static PyObject *MainParticle2_setTable(MainParticle2 *self, PyObject *arg)
{
    if (MainParticle2_set_table(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MainParticle2_getTable(MainParticle2 *self)
{
    return Py_NewRef(self->table);
}

static PyObject *MainParticle2_get_env(MainParticle2 *self, void *closure)
{
    return Py_NewRef(self->env);
}

static int MainParticle2_set_env(MainParticle2 *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete env.");

        return -1;
    }

    TableStream *replacement = Asig_GetTable(value);
    if (!replacement)
    {
        return -1;
    }

    if (granular_error(asig_particle2_set_env(&self->dsp, replacement->core)) < 0)
    {
        Py_DECREF(replacement);

        return -1;
    }

    Py_SETREF(self->env, replacement);

    return 0;
}

static PyObject *MainParticle2_setEnv(MainParticle2 *self, PyObject *arg)
{
    if (MainParticle2_set_env(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *MainParticle2_getEnv(MainParticle2 *self)
{
    return Py_NewRef(self->env);
}

static PyObject *MainParticle2_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *table = NULL;
    PyObject *env = NULL;
    PyObject *dens = NULL;
    PyObject *pitch = NULL;
    PyObject *pos = NULL;
    PyObject *dur = NULL;
    PyObject *dev = NULL;
    PyObject *pan = NULL;
    PyObject *filterq = NULL;
    PyObject *filtertype = NULL;
    PyObject *filterfreq = NULL;
    int channels = 1;
    /* Existing constructor keyword order. */
    static char *keywords[] = {"table", "env", "dens", "pitch", "pos", "dur", "dev", "pan", "filterfreq", "filterq", "filtertype", "chnls", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO|OOOOOOOOOi",
        keywords,
        &table,
        &env,
        &dens,
        &pitch,
        &pos,
        &dur,
        &dev,
        &pan,
        &filterfreq,
        &filterq,
        &filtertype,
        &channels
    ))
    {
        return NULL;
    }

    if (channels < 1)
    {
        channels = 1;
    }

    MainParticle2 *self = (MainParticle2 *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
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

    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        PyErr_SetString(PyExc_RuntimeError, "Random state is unavailable.");
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_particle2_init_from_server(
        &self->dsp,
        server,
        self->table->core,
        self->env->core,
        channels,
        &state->rand_seed,
        NULL
    );
    if (granular_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MainParticle2_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (dens)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDens", dens);
    }

    if (pitch)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setPitch", pitch);
    }

    if (pos)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setPos", pos);
    }

    if (dur)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDur", dur);
    }

    if (dev)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDev", dev);
    }

    if (pan)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setPan", pan);
    }

    if (filterq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFilterq", filterq);
    }

    if (filtertype)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFiltertype", filtertype);
    }

    if (filterfreq)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFilterfreq", filterfreq);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    if (Server_generateSeed((Server *)self->server, MAINPARTICLE_ID) < 0)
    {
        PyErr_SetString(PyExc_RuntimeError, "Cannot initialize granular random state.");
        Py_DECREF(self);

        return NULL;
    }

    return (PyObject *)self;
}

/* Native-backed properties and immutable binding identities for MainParticle2. */
static PyGetSetDef MainParticle2_getset[] = {
    {"table", (getter)MainParticle2_get_table, (setter)MainParticle2_set_table, NULL, NULL},
    {"env", (getter)MainParticle2_get_env, (setter)MainParticle2_set_env, NULL, NULL},
    {"dens", (getter)MainParticle2_get_dens, (setter)MainParticle2_set_dens, NULL, NULL},
    {"pitch", (getter)MainParticle2_get_pitch, (setter)MainParticle2_set_pitch, NULL, NULL},
    {"pos", (getter)MainParticle2_get_pos, (setter)MainParticle2_set_pos, NULL, NULL},
    {"dur", (getter)MainParticle2_get_dur, (setter)MainParticle2_set_dur, NULL, NULL},
    {"dev", (getter)MainParticle2_get_dev, (setter)MainParticle2_set_dev, NULL, NULL},
    {"pan", (getter)MainParticle2_get_pan, (setter)MainParticle2_set_pan, NULL, NULL},
    {"filterq", (getter)MainParticle2_get_filterq, (setter)MainParticle2_set_filterq, NULL, NULL},
    {"filtertype", (getter)MainParticle2_get_filtertype, (setter)MainParticle2_set_filtertype, NULL, NULL},
    {"filterfreq", (getter)MainParticle2_get_filterfreq, (setter)MainParticle2_set_filterfreq, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for MainParticle2. */
static PyMemberDef MainParticle2_members[] = {
    {"server", T_OBJECT_EX, offsetof(MainParticle2, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(MainParticle2, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for MainParticle2. */
static PyMethodDef MainParticle2_methods[] = {
    {"getServer", (PyCFunction)MainParticle2_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)MainParticle2_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)MainParticle2_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)MainParticle2_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"getTable", (PyCFunction)MainParticle2_getTable, METH_NOARGS, "getTable."},
    {"setTable", (PyCFunction)MainParticle2_setTable, METH_O, "setTable."},
    {"getEnv", (PyCFunction)MainParticle2_getEnv, METH_NOARGS, "getEnv."},
    {"setEnv", (PyCFunction)MainParticle2_setEnv, METH_O, "setEnv."},
    {"setDens", (PyCFunction)MainParticle2_setDens, METH_O, "setDens."},
    {"setPitch", (PyCFunction)MainParticle2_setPitch, METH_O, "setPitch."},
    {"setPos", (PyCFunction)MainParticle2_setPos, METH_O, "setPos."},
    {"setDur", (PyCFunction)MainParticle2_setDur, METH_O, "setDur."},
    {"setDev", (PyCFunction)MainParticle2_setDev, METH_O, "setDev."},
    {"setPan", (PyCFunction)MainParticle2_setPan, METH_O, "setPan."},
    {"setFilterq", (PyCFunction)MainParticle2_setFilterq, METH_O, "setFilterq."},
    {"setFiltertype", (PyCFunction)MainParticle2_setFiltertype, METH_O, "setFiltertype."},
    {"setFilterfreq", (PyCFunction)MainParticle2_setFilterfreq, METH_O, "setFilterfreq."},
    {NULL}
};

/* Python heap type slots for MainParticle2. */
static PyType_Slot MainParticle2Type_slots[] = {
    {Py_tp_doc, "MainParticle2 objects. Accumulation of multiples bandpass filtered grains of sound."},
    {Py_tp_dealloc, MainParticle2_dealloc},
    {Py_tp_traverse, MainParticle2_traverse},
    {Py_tp_clear, MainParticle2_clear},
    {Py_tp_methods, MainParticle2_methods},
    {Py_tp_members, MainParticle2_members},
    {Py_tp_getset, MainParticle2_getset},
    {Py_tp_new, MainParticle2_new},
    {0, NULL}
};

/* Python heap type specification for MainParticle2. */
static PyType_Spec MainParticle2Type_spec = {
    "_pyo.MainParticle2_base", sizeof(MainParticle2), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, MainParticle2Type_slots
};

PyTypeObject *PyoCreateMainParticle2Type(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MainParticle2Type_spec, NULL);
}

/* Independently scheduled component view retaining its native producer owner. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_output dsp;
} GranularOutput;

static void GranularOutput_compute(GranularOutput *self)
{
    asig_output_process(&self->dsp);
}

static int GranularOutput_traverse(GranularOutput *self, visitproc visit, void *arg)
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

static int GranularOutput_clear(GranularOutput *self)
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
    Py_CLEAR(self->producer);
    Py_CLEAR(self->server);

    return 0;
}

static void GranularOutput_dealloc(GranularOutput *self)
{
    pyo_GC_UNTRACK(self);
    GranularOutput_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *GranularOutput_getServer(GranularOutput *self)
{
    GET_SERVER
}

static PyObject *GranularOutput_getStream(GranularOutput *self)
{
    GET_STREAM
}

static PyObject *GranularOutput_play(GranularOutput *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *GranularOutput_stop(GranularOutput *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *GranularOutput_setMul(GranularOutput *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *GranularOutput_setAdd(GranularOutput *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *GranularOutput_setDiv(GranularOutput *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *GranularOutput_setSub(GranularOutput *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *GranularOutput_multiply(GranularOutput *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *GranularOutput_add(GranularOutput *self, PyObject *arg)
{
    ADD
}

static PyObject *GranularOutput_sub(GranularOutput *self, PyObject *arg)
{
    SUB
}

static PyObject *GranularOutput_div(GranularOutput *self, PyObject *arg)
{
    DIV
}

static PyObject *GranularOutput_inplace_multiply(GranularOutput *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *GranularOutput_inplace_add(GranularOutput *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *GranularOutput_inplace_sub(GranularOutput *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *GranularOutput_inplace_div(GranularOutput *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *GranularOutput_get_mul(GranularOutput *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int GranularOutput_set_mul(GranularOutput *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = GranularOutput_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *GranularOutput_get_add(GranularOutput *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int GranularOutput_set_add(GranularOutput *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = GranularOutput_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *GranularOutput_out(GranularOutput *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *GranularOutput_new_kind(PyTypeObject *type, PyObject *args, PyObject *kwds, int kind)
{
    PyObject *producer, *mul = NULL, *add = NULL;
    int channel = 0;
    /* Existing component-view constructor keywords. */
    static char *time_keywords[] = {"mainPlayer", NULL};
    static char *channel_keywords[] = {"mainSplitter", "chnl", "mul", "add", NULL};
    if (kind == 0)
    {
        if (!PyArg_ParseTupleAndKeywords(args, kwds, "O", time_keywords, &producer))
        {
            return NULL;
        }
    }
    else if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "Oi|OO",
        channel_keywords,
        &producer,
        &channel,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    PyTypeObject *expected = PyoType_GetCurrent(kind == 0 ? PYO_RUNTIME_TYPE_LOOPER :
        kind == 1 ? PYO_RUNTIME_TYPE_MAINPARTICLE : PYO_RUNTIME_TYPE_MAINPARTICLE2);
    if (!PyObject_TypeCheck(producer, expected))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a matching granular producer.");

        return NULL;
    }

    const asig_stream *source;
    double rate;
    int frames;
    if (kind == 0)
    {
        Looper *owner = (Looper *)producer;
        source = &owner->dsp.time_stream;
        rate = owner->dsp.base.sr;
        frames = owner->dsp.base.bufsize;
    }
    else
    {
        asig_multi_output *base = kind == 1 ? &((MainParticle *)producer)->dsp.base :
            &((MainParticle2 *)producer)->dsp.base;
        source = asig_multi_output_get_output(base, (size_t)channel);
        rate = base->sr;
        frames = base->bufsize;
    }

    GranularOutput *self = (GranularOutput *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    self->producer = Py_NewRef(producer);
    INIT_OBJECT_COMMON_DSP
    if (granular_error(asig_output_init(&self->dsp, rate, frames, source, NULL)) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(GranularOutput_compute));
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

static PyObject *LooperTimeStream_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    return GranularOutput_new_kind(type, args, kwds, 0);
}

/* Native-backed properties and immutable binding identities for GranularOutput. */
static PyGetSetDef LooperTimeStream_getset[] = {
    {"mul", (getter)GranularOutput_get_mul, (setter)GranularOutput_set_mul, NULL, NULL},
    {"add", (getter)GranularOutput_get_add, (setter)GranularOutput_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for GranularOutput. */
static PyMemberDef LooperTimeStream_members[] = {
    {"server", T_OBJECT_EX, offsetof(GranularOutput, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(GranularOutput, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for GranularOutput. */
static PyMethodDef LooperTimeStream_methods[] = {
    {"getServer", (PyCFunction)GranularOutput_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)GranularOutput_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)GranularOutput_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)GranularOutput_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)GranularOutput_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)GranularOutput_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)GranularOutput_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)GranularOutput_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)GranularOutput_setSub, METH_O, "setSub."},
    {NULL}
};

/* Python heap type slots for GranularOutput. */
static PyType_Slot LooperTimeStreamType_slots[] = {
    {Py_tp_dealloc, GranularOutput_dealloc},
    {Py_tp_traverse, GranularOutput_traverse},
    {Py_tp_clear, GranularOutput_clear},
    {Py_tp_methods, LooperTimeStream_methods},
    {Py_tp_members, LooperTimeStream_members},
    {Py_tp_getset, LooperTimeStream_getset},
    {Py_tp_new, LooperTimeStream_new},
    {Py_nb_multiply, GranularOutput_multiply},
    {Py_nb_add, GranularOutput_add},
    {Py_nb_subtract, GranularOutput_sub},
    {Py_nb_true_divide, GranularOutput_div},
    {Py_nb_inplace_multiply, GranularOutput_inplace_multiply},
    {Py_nb_inplace_add, GranularOutput_inplace_add},
    {Py_nb_inplace_subtract, GranularOutput_inplace_sub},
    {Py_nb_inplace_true_divide, GranularOutput_inplace_div},
    {0, NULL}
};

/* Python heap type specification for GranularOutput. */
static PyType_Spec LooperTimeStreamType_spec = {
    "_pyo.LooperTimeStream_base", sizeof(GranularOutput), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, LooperTimeStreamType_slots
};

PyTypeObject *PyoCreateLooperTimeStreamType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &LooperTimeStreamType_spec, NULL);
}

static PyObject *Particle_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    return GranularOutput_new_kind(type, args, kwds, 1);
}

/* Native-backed properties and immutable binding identities for GranularOutput. */
static PyGetSetDef Particle_getset[] = {
    {"mul", (getter)GranularOutput_get_mul, (setter)GranularOutput_set_mul, NULL, NULL},
    {"add", (getter)GranularOutput_get_add, (setter)GranularOutput_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for GranularOutput. */
static PyMemberDef Particle_members[] = {
    {"server", T_OBJECT_EX, offsetof(GranularOutput, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(GranularOutput, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for GranularOutput. */
static PyMethodDef Particle_methods[] = {
    {"getServer", (PyCFunction)GranularOutput_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)GranularOutput_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)GranularOutput_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)GranularOutput_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)GranularOutput_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)GranularOutput_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)GranularOutput_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)GranularOutput_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)GranularOutput_setSub, METH_O, "setSub."},
    {NULL}
};

/* Python heap type slots for GranularOutput. */
static PyType_Slot ParticleType_slots[] = {
    {Py_tp_dealloc, GranularOutput_dealloc},
    {Py_tp_traverse, GranularOutput_traverse},
    {Py_tp_clear, GranularOutput_clear},
    {Py_tp_methods, Particle_methods},
    {Py_tp_members, Particle_members},
    {Py_tp_getset, Particle_getset},
    {Py_tp_new, Particle_new},
    {Py_nb_multiply, GranularOutput_multiply},
    {Py_nb_add, GranularOutput_add},
    {Py_nb_subtract, GranularOutput_sub},
    {Py_nb_true_divide, GranularOutput_div},
    {Py_nb_inplace_multiply, GranularOutput_inplace_multiply},
    {Py_nb_inplace_add, GranularOutput_inplace_add},
    {Py_nb_inplace_subtract, GranularOutput_inplace_sub},
    {Py_nb_inplace_true_divide, GranularOutput_inplace_div},
    {0, NULL}
};

/* Python heap type specification for GranularOutput. */
static PyType_Spec ParticleType_spec = {
    "_pyo.Particle_base", sizeof(GranularOutput), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, ParticleType_slots
};

PyTypeObject *PyoCreateParticleType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ParticleType_spec, NULL);
}

static PyObject *Particle2_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    return GranularOutput_new_kind(type, args, kwds, 2);
}

/* Native-backed properties and immutable binding identities for GranularOutput. */
static PyGetSetDef Particle2_getset[] = {
    {"mul", (getter)GranularOutput_get_mul, (setter)GranularOutput_set_mul, NULL, NULL},
    {"add", (getter)GranularOutput_get_add, (setter)GranularOutput_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for GranularOutput. */
static PyMemberDef Particle2_members[] = {
    {"server", T_OBJECT_EX, offsetof(GranularOutput, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(GranularOutput, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for GranularOutput. */
static PyMethodDef Particle2_methods[] = {
    {"getServer", (PyCFunction)GranularOutput_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)GranularOutput_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)GranularOutput_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)GranularOutput_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)GranularOutput_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)GranularOutput_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)GranularOutput_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)GranularOutput_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)GranularOutput_setSub, METH_O, "setSub."},
    {NULL}
};

/* Python heap type slots for GranularOutput. */
static PyType_Slot Particle2Type_slots[] = {
    {Py_tp_dealloc, GranularOutput_dealloc},
    {Py_tp_traverse, GranularOutput_traverse},
    {Py_tp_clear, GranularOutput_clear},
    {Py_tp_methods, Particle2_methods},
    {Py_tp_members, Particle2_members},
    {Py_tp_getset, Particle2_getset},
    {Py_tp_new, Particle2_new},
    {Py_nb_multiply, GranularOutput_multiply},
    {Py_nb_add, GranularOutput_add},
    {Py_nb_subtract, GranularOutput_sub},
    {Py_nb_true_divide, GranularOutput_div},
    {Py_nb_inplace_multiply, GranularOutput_inplace_multiply},
    {Py_nb_inplace_add, GranularOutput_inplace_add},
    {Py_nb_inplace_subtract, GranularOutput_inplace_sub},
    {Py_nb_inplace_true_divide, GranularOutput_inplace_div},
    {0, NULL}
};

/* Python heap type specification for GranularOutput. */
static PyType_Spec Particle2Type_spec = {
    "_pyo.Particle2_base", sizeof(GranularOutput), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, Particle2Type_slots
};

PyTypeObject *PyoCreateParticle2Type(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &Particle2Type_spec, NULL);
}
