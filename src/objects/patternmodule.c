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
#include "streammodule.h"
#include "servermodule.h"
#include "structmember.h"

#include <string.h>

/* Translate native failures before changing retained providers or callables. */
static int pattern_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid event timer configuration, connection or recursive processing.");
    }

    return -1;
}

/* Pin each live Python function and argument until that invocation has returned. */
static void pattern_invoke(PyObject *callable, PyObject *argument)
{
    Py_INCREF(callable);
    Py_INCREF(argument);
    PyObject *result = argument == Py_None ? PyObject_CallNoArgs(callable) : PyObject_CallOneArg(callable, argument);
    if (!result)
    {
        PyErr_Print();
    }
    else
    {
        Py_DECREF(result);
    }

    Py_DECREF(argument);
    Py_DECREF(callable);
}

/* Python event ownership and concrete native Pattern state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter time;
    PyObject *callable;
    PyObject *argument;
    asig_pattern dsp;
} Pattern;

static void Pattern_callback(void *object, int offset)
{
    Pattern *self = object;
    (void)offset;
    pattern_invoke(self->callable, self->argument);
}

static void Pattern_compute(Pattern *self)
{
    Py_INCREF(self);
    PyObject *provider = Py_XNewRef(self->time.object);
    PyObject *stream = Py_XNewRef((PyObject *)self->time.stream);
    if (pattern_error(asig_pattern_process(&self->dsp)) < 0)
    {
        PyErr_Print();
    }

    Py_XDECREF(stream);
    Py_XDECREF(provider);
    Py_DECREF(self);
}

static int Pattern_traverse(Pattern *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->time.object);
    Py_VISIT(self->time.stream);
    Py_VISIT(self->callable);
    Py_VISIT(self->argument);

    return 0;
}

static int Pattern_clear(Pattern *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_pattern_destroy(&self->dsp);
    Asig_ClearParameter(&self->time);
    Py_CLEAR(self->callable);
    Py_CLEAR(self->argument);
    Py_CLEAR(self->server);

    return 0;
}

static void Pattern_dealloc(Pattern *self)
{
    pyo_GC_UNTRACK(self);
    Pattern_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Pattern_getServer(Pattern *self)
{
    GET_SERVER
}

static PyObject *Pattern_getStream(Pattern *self)
{
    GET_STREAM
}

static PyObject *Pattern_play(Pattern *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
    if (result && pattern_error(asig_pattern_reset(&self->dsp)) < 0)
    {
        Py_DECREF(result);
        return NULL;
    }

    return result;
}

static PyObject *Pattern_stop(Pattern *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Pattern_setFunction(Pattern *self, PyObject *arg)
{
    if (!PyCallable_Check(arg))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a Python callable.");
        return NULL;
    }

    PyObject *previous = self->callable;
    self->callable = Py_NewRef(arg);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static void Pattern_apply_time(void *object, double time, const asig_stream *source)
{
    Pattern *self = object;
    pattern_error(asig_pattern_set_time(&self->dsp, time, source));
}

static PyObject *Pattern_setTime(Pattern *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->time, Pattern_apply_time, self, self->dsp.base.bufsize);
}

static PyObject *Pattern_get_time(Pattern *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->time, self->dsp.time);
}

static int Pattern_set_time(Pattern *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete timer interval.");
        return -1;
    }

    PyObject *result = Pattern_setTime(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Pattern_setArg(Pattern *self, PyObject *arg)
{
    PyObject *previous = self->argument;
    self->argument = Py_NewRef(arg);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *Pattern_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *callable, *time = NULL, *argument = Py_None;
    /* Preserve public constructor names and argument order. */
    static char *keywords[] = {"callable", "time", "arg", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OO", keywords, &callable, &time, &argument))
    {
        return NULL;
    }

    if (!PyCallable_Check(callable))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a Python callable.");
        return NULL;
    }

    Pattern *self = (Pattern *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    self->callable = Py_NewRef(callable);
    self->argument = Py_NewRef(argument);
    if (pattern_error(asig_pattern_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        1,
        Pattern_callback,
        self,
        NULL
    )) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (time)
    {
        PyObject *result = Pattern_setTime(self, time);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Pattern_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Native-backed connection properties for Pattern. */
static PyGetSetDef Pattern_getset[] = {
    {"time", (getter)Pattern_get_time, (setter)Pattern_set_time, NULL, NULL},
    {NULL}
};

/* Immutable server and stream identities for Pattern. */
static PyMemberDef Pattern_members[] = {
    {"server", T_OBJECT_EX, offsetof(Pattern, server), READONLY, "server."},
    {"stream", T_OBJECT_EX, offsetof(Pattern, stream), READONLY, "stream."},
    {NULL}
};

/* Public scheduling, callback and connection methods for Pattern. */
static PyMethodDef Pattern_methods[] = {
    {"getServer", (PyCFunction)Pattern_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Pattern_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Pattern_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Pattern_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setFunction", (PyCFunction)Pattern_setFunction, METH_O, "setFunction."},
    {"setTime", (PyCFunction)Pattern_setTime, METH_O, "setTime."},
    {"setArg", (PyCFunction)Pattern_setArg, METH_O, "setArg."},
    {NULL}
};

/* Heap-type lifecycle for Pattern. */
static PyType_Slot PatternType_slots[] = {
    {Py_tp_dealloc, Pattern_dealloc},
    {Py_tp_traverse, Pattern_traverse},
    {Py_tp_clear, Pattern_clear},
    {Py_tp_getset, Pattern_getset},
    {Py_tp_members, Pattern_members},
    {Py_tp_methods, Pattern_methods},
    {Py_tp_new, Pattern_new},
    {0, NULL}
};

/* Public base-object identity for Pattern. */
static PyType_Spec PatternType_spec = {
    "_pyo.Pattern_base", sizeof(Pattern), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, PatternType_slots
};

PyTypeObject *PyoCreatePatternType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &PatternType_spec, NULL);
}

/* Python event ownership and concrete native Score state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter input;
    PyObject *prefix;
    asig_score dsp;
} Score;

static void Score_callback(void *object, int value, int offset)
{
    Score *self = object;
    (void)offset;
    PyObject *command = PyUnicode_FromFormat("%U%d()\n", self->prefix, value);
    if (!command)
    {
        PyErr_Print();
        return;
    }

    const char *text = PyUnicode_AsUTF8(command);
    if (text)
    {
        PyRun_SimpleString(text);
    }
    else
    {
        PyErr_Print();
    }

    Py_DECREF(command);
}

static void Score_compute(Score *self)
{
    Py_INCREF(self);
    PyObject *provider = Py_XNewRef(self->input.object);
    PyObject *stream = Py_XNewRef((PyObject *)self->input.stream);
    if (pattern_error(asig_score_process(&self->dsp)) < 0)
    {
        PyErr_Print();
    }

    Py_XDECREF(stream);
    Py_XDECREF(provider);
    Py_DECREF(self);
}

static int Score_traverse(Score *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->prefix);

    return 0;
}

static int Score_clear(Score *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_score_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Py_CLEAR(self->prefix);
    Py_CLEAR(self->server);

    return 0;
}

static void Score_dealloc(Score *self)
{
    pyo_GC_UNTRACK(self);
    Score_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Score_getServer(Score *self)
{
    GET_SERVER
}

static PyObject *Score_getStream(Score *self)
{
    GET_STREAM
}

static PyObject *Score_play(Score *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Score_stop(Score *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Score_setInput(Score *self, PyObject *arg)
{
    Stream *stream = Asig_GetStream(arg, self->dsp.base.bufsize);
    if (!stream)
    {
        return NULL;
    }

    if (pattern_error(asig_score_set_input(&self->dsp, stream->core)) < 0)
    {
        Py_DECREF(stream);
        return NULL;
    }

    AsigParameter previous = self->input;
    self->input.object = Py_NewRef(arg);
    self->input.stream = stream;
    Asig_ClearParameter(&previous);
    Py_RETURN_NONE;
}

static PyObject *Score_get_input(Score *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input.object);
}

static int Score_set_input(Score *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete score input.");
        return -1;
    }

    PyObject *result = Score_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Score_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    const char *prefix = "event_";
    /* Preserve public constructor names and argument order. */
    static char *keywords[] = {"input", "fname", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|s", keywords, &input, &prefix))
    {
        return NULL;
    }

    Score *self = (Score *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    self->prefix = PyUnicode_FromString(prefix);
    if (!self->prefix)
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
    if (pattern_error(asig_score_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input.stream->core,
        Score_callback,
        self,
        NULL
    )) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Score_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Native-backed connection properties for Score. */
static PyGetSetDef Score_getset[] = {
    {"input", (getter)Score_get_input, (setter)Score_set_input, NULL, NULL},
    {NULL}
};

/* Immutable server and stream identities for Score. */
static PyMemberDef Score_members[] = {
    {"server", T_OBJECT_EX, offsetof(Score, server), READONLY, "server."},
    {"stream", T_OBJECT_EX, offsetof(Score, stream), READONLY, "stream."},
    {NULL}
};

/* Public scheduling, callback and connection methods for Score. */
static PyMethodDef Score_methods[] = {
    {"getServer", (PyCFunction)Score_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Score_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Score_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Score_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setInput", (PyCFunction)Score_setInput, METH_O, "setInput."},
    {NULL}
};

/* Heap-type lifecycle for Score. */
static PyType_Slot ScoreType_slots[] = {
    {Py_tp_dealloc, Score_dealloc},
    {Py_tp_traverse, Score_traverse},
    {Py_tp_clear, Score_clear},
    {Py_tp_getset, Score_getset},
    {Py_tp_members, Score_members},
    {Py_tp_methods, Score_methods},
    {Py_tp_new, Score_new},
    {0, NULL}
};

/* Public base-object identity for Score. */
static PyType_Spec ScoreType_spec = {
    "_pyo.Score_base", sizeof(Score), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, ScoreType_slots
};

PyTypeObject *PyoCreateScoreType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ScoreType_spec, NULL);
}

/* Python event ownership and concrete native CallAfter state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PyObject *callable;
    PyObject *argument;
    asig_call_after dsp;
} CallAfter;

static void CallAfter_callback(void *object, int offset)
{
    CallAfter *self = object;
    (void)offset;
    pattern_invoke(self->callable, self->argument);
}

static void CallAfter_compute(CallAfter *self)
{
    Py_INCREF(self);
    if (pattern_error(asig_call_after_process(&self->dsp)) < 0)
    {
        PyErr_Print();
    }

    Py_DECREF(self);
}

static int CallAfter_traverse(CallAfter *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->callable);
    Py_VISIT(self->argument);

    return 0;
}

static int CallAfter_clear(CallAfter *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_call_after_destroy(&self->dsp);
    Py_CLEAR(self->callable);
    Py_CLEAR(self->argument);
    Py_CLEAR(self->server);

    return 0;
}

static void CallAfter_dealloc(CallAfter *self)
{
    pyo_GC_UNTRACK(self);
    CallAfter_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *CallAfter_getServer(CallAfter *self)
{
    GET_SERVER
}

static PyObject *CallAfter_getStream(CallAfter *self)
{
    GET_STREAM
}

static PyObject *CallAfter_play(CallAfter *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
    if (result && pattern_error(asig_call_after_reset(&self->dsp)) < 0)
    {
        Py_DECREF(result);
        return NULL;
    }

    return result;
}

static PyObject *CallAfter_stop(CallAfter *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *CallAfter_setTime(CallAfter *self, PyObject *arg)
{
    double time = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || pattern_error(asig_call_after_set_time(&self->dsp, time)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *CallAfter_setArg(CallAfter *self, PyObject *arg)
{
    PyObject *previous = self->argument;
    self->argument = Py_NewRef(arg);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *CallAfter_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *callable, *argument = Py_None;
    double time = 1;
    /* Preserve public constructor names and argument order. */
    static char *keywords[] = {"callable", "time", "arg", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|dO", keywords, &callable, &time, &argument))
    {
        return NULL;
    }

    if (!PyCallable_Check(callable))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a Python callable.");
        return NULL;
    }

    CallAfter *self = (CallAfter *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    self->callable = Py_NewRef(callable);
    self->argument = Py_NewRef(argument);
    if (pattern_error(asig_call_after_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        time,
        CallAfter_callback,
        self,
        NULL
    )) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(CallAfter_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Native-backed connection properties for CallAfter. */
static PyGetSetDef CallAfter_getset[] = {
    {NULL}
};

/* Immutable server and stream identities for CallAfter. */
static PyMemberDef CallAfter_members[] = {
    {"server", T_OBJECT_EX, offsetof(CallAfter, server), READONLY, "server."},
    {"stream", T_OBJECT_EX, offsetof(CallAfter, stream), READONLY, "stream."},
    {NULL}
};

/* Public scheduling, callback and connection methods for CallAfter. */
static PyMethodDef CallAfter_methods[] = {
    {"getServer", (PyCFunction)CallAfter_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)CallAfter_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)CallAfter_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)CallAfter_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setTime", (PyCFunction)CallAfter_setTime, METH_O, "setTime."},
    {"setArg", (PyCFunction)CallAfter_setArg, METH_O, "setArg."},
    {NULL}
};

/* Heap-type lifecycle for CallAfter. */
static PyType_Slot CallAfterType_slots[] = {
    {Py_tp_dealloc, CallAfter_dealloc},
    {Py_tp_traverse, CallAfter_traverse},
    {Py_tp_clear, CallAfter_clear},
    {Py_tp_getset, CallAfter_getset},
    {Py_tp_members, CallAfter_members},
    {Py_tp_methods, CallAfter_methods},
    {Py_tp_new, CallAfter_new},
    {0, NULL}
};

/* Public base-object identity for CallAfter. */
static PyType_Spec CallAfterType_spec = {
    "_pyo.CallAfter_base", sizeof(CallAfter), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, CallAfterType_slots
};

PyTypeObject *PyoCreateCallAfterType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &CallAfterType_spec, NULL);
}

/* Python event ownership and concrete native CallAlways state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PyObject *callable;
    PyObject *argument;
    asig_call_always dsp;
} CallAlways;

static void CallAlways_callback(void *object, int offset)
{
    CallAlways *self = object;
    (void)offset;
    pattern_invoke(self->callable, self->argument);
}

static void CallAlways_compute(CallAlways *self)
{
    Py_INCREF(self);
    if (pattern_error(asig_call_always_process(&self->dsp)) < 0)
    {
        PyErr_Print();
    }

    Py_DECREF(self);
}

static int CallAlways_traverse(CallAlways *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->callable);
    Py_VISIT(self->argument);

    return 0;
}

static int CallAlways_clear(CallAlways *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_call_always_destroy(&self->dsp);
    Py_CLEAR(self->callable);
    Py_CLEAR(self->argument);
    Py_CLEAR(self->server);

    return 0;
}

static void CallAlways_dealloc(CallAlways *self)
{
    pyo_GC_UNTRACK(self);
    CallAlways_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *CallAlways_getServer(CallAlways *self)
{
    GET_SERVER
}

static PyObject *CallAlways_getStream(CallAlways *self)
{
    GET_STREAM
}

static PyObject *CallAlways_play(CallAlways *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *CallAlways_stop(CallAlways *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *CallAlways_setArg(CallAlways *self, PyObject *arg)
{
    PyObject *previous = self->argument;
    self->argument = Py_NewRef(arg);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *CallAlways_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *callable, *argument = Py_None;
    /* Preserve public constructor names and argument order. */
    static char *keywords[] = {"callable", "arg", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|O", keywords, &callable, &argument))
    {
        return NULL;
    }

    if (!PyCallable_Check(callable))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a Python callable.");
        return NULL;
    }

    CallAlways *self = (CallAlways *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    self->callable = Py_NewRef(callable);
    self->argument = Py_NewRef(argument);
    if (pattern_error(asig_call_always_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        CallAlways_callback,
        self,
        NULL
    )) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(CallAlways_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Native-backed connection properties for CallAlways. */
static PyGetSetDef CallAlways_getset[] = {
    {NULL}
};

/* Immutable server and stream identities for CallAlways. */
static PyMemberDef CallAlways_members[] = {
    {"server", T_OBJECT_EX, offsetof(CallAlways, server), READONLY, "server."},
    {"stream", T_OBJECT_EX, offsetof(CallAlways, stream), READONLY, "stream."},
    {NULL}
};

/* Public scheduling, callback and connection methods for CallAlways. */
static PyMethodDef CallAlways_methods[] = {
    {"getServer", (PyCFunction)CallAlways_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)CallAlways_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)CallAlways_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)CallAlways_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setArg", (PyCFunction)CallAlways_setArg, METH_O, "setArg."},
    {NULL}
};

/* Heap-type lifecycle for CallAlways. */
static PyType_Slot CallAlwaysType_slots[] = {
    {Py_tp_dealloc, CallAlways_dealloc},
    {Py_tp_traverse, CallAlways_traverse},
    {Py_tp_clear, CallAlways_clear},
    {Py_tp_getset, CallAlways_getset},
    {Py_tp_members, CallAlways_members},
    {Py_tp_methods, CallAlways_methods},
    {Py_tp_new, CallAlways_new},
    {0, NULL}
};

/* Public base-object identity for CallAlways. */
static PyType_Spec CallAlwaysType_spec = {
    "_pyo.CallAlways_base", sizeof(CallAlways), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, CallAlwaysType_slots
};

PyTypeObject *PyoCreateCallAlwaysType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &CallAlwaysType_spec, NULL);
}
