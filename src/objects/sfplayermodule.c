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

#define PY_SSIZE_T_CLEAN

#include <Python.h>
#include "structmember.h"
#include <math.h>
#include "pyomodule.h"
#include "streammodule.h"
#include "servermodule.h"
#include "dummymodule.h"
#include "asigmodule.h"

#include <string.h>

/* Translate backend errors into Python exceptions at the binding boundary. */
static int sfplayer_error(asig_status status)
{
    if (status == ASIG_OK)
    {
        return 0;
    }

    if (status == ASIG_OUT_OF_MEMORY)
    {
        PyErr_NoMemory();
    }
    else if (status == ASIG_IO_ERROR)
    {
        PyErr_SetString(PyExc_OSError, "Soundfile I/O failed.");
    }
    else
    {
        asig_soundfile error = {0};
        error.status = status;
        PyErr_SetString(PyExc_ValueError, asig_soundfile_error(&error));
    }

    return -1;
}

/* Python ownership for one native multichannel file producer. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter speed;
    asig_sf_player dsp;
} SfPlayer;

static void SfPlayer_compute_next_data_frame(SfPlayer *self)
{
    asig_status status = asig_sf_player_process(&self->dsp);
    if (sfplayer_error(status) < 0)
    {
        PyErr_Print();
    }
}

static int SfPlayer_traverse(SfPlayer *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->speed.object);
    Py_VISIT(self->speed.stream);

    return 0;
}

static int SfPlayer_clear(SfPlayer *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_sf_player_destroy(&self->dsp);
    Asig_ClearParameter(&self->speed);
    Py_CLEAR(self->server);

    return 0;
}

static void SfPlayer_dealloc(SfPlayer *self)
{
    pyo_GC_UNTRACK(self);
    SfPlayer_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *SfPlayer_getServer(SfPlayer *self)
{
    Py_INCREF(self->server);

    return self->server;
}

static PyObject *SfPlayer_getStream(SfPlayer *self)
{
    Py_INCREF(self->stream);

    return (PyObject *)self->stream;
}

static PyObject *SfPlayer_getTriggerStream(SfPlayer *self)
{
    TriggerStream *stream;
    MAKE_NEW_TRIGGER_STREAM(stream, PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM), NULL);
    if (!stream)
    {
        return NULL;
    }

    TriggerStream_setData(stream, self->dsp.triggers);
    Py_INCREF(self);
    stream->owner = (PyObject *)self;

    return (PyObject *)stream;
}

static PyObject *SfPlayer_get_trigger_stream(SfPlayer *self, void *closure)
{
    (void)closure;

    return SfPlayer_getTriggerStream(self);
}

static PyObject *SfPlayer_getChannels(SfPlayer *self)
{
    return PyLong_FromSize_t(self->dsp.base.output_count);
}

static void SfPlayer_apply_speed(void *object, double value, const asig_stream *source)
{
    asig_sf_player *self = object;
    if (source)
    {
        asig_sf_player_set_speed_stream(self, source);
    }
    else
    {
        asig_sf_player_set_speed(self, value);
    }
}

static PyObject *SfPlayer_setSpeed(SfPlayer *self, PyObject *arg)
{
    if (arg && PyNumber_Check(arg))
    {
        double value = PyFloat_AsDouble(arg);
        if (PyErr_Occurred())
        {
            return NULL;
        }

        if (!isfinite(value))
        {
            PyErr_SetString(PyExc_ValueError, "Playback speed must be finite.");
            return NULL;
        }
    }

    return Asig_SetParameter(arg, &self->speed, SfPlayer_apply_speed, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *SfPlayer_setLoop(SfPlayer *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    asig_sf_player_set_loop(&self->dsp, value != 0);

    Py_RETURN_NONE;
}

static PyObject *SfPlayer_setOffset(SfPlayer *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || sfplayer_error(asig_sf_player_set_offset(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *SfPlayer_setInterp(SfPlayer *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (value < 0 || value > 4)
    {
        PyErr_SetString(PyExc_ValueError, "Interpolation selector must be between zero and four.");
        return NULL;
    }

    asig_sf_player_set_interp(&self->dsp, (int)value);

    Py_RETURN_NONE;
}

static PyObject *SfPlayer_setSound(SfPlayer *self, PyObject *args)
{
    const char *path;
    Py_ssize_t size;
    if (!PyArg_ParseTuple(args, "s#", &path, &size))
    {
        return NULL;
    }

    if ((Py_ssize_t)strlen(path) != size)
    {
        PyErr_SetString(PyExc_ValueError, "Soundfile path contains NUL characters.");
        return NULL;
    }

    if (sfplayer_error(asig_sf_player_set_sound(&self->dsp, path)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *SfPlayer_play(SfPlayer *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_PlayStream((PyObject *)self, self->server, &self->dsp.base.stream,
                                      self->dsp.base.sr, self->dsp.base.bufsize, args, kwds, 0);
    if (result)
    {
        asig_sf_player_reset(&self->dsp);
    }

    return result;
}

static PyObject *SfPlayer_out(SfPlayer *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_PlayStream((PyObject *)self, self->server, &self->dsp.base.stream,
                                      self->dsp.base.sr, self->dsp.base.bufsize, args, kwds, 1);
    if (result)
    {
        asig_sf_player_reset(&self->dsp);
    }

    return result;
}

static PyObject *SfPlayer_stop(SfPlayer *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
    if (result && !self->dsp.base.stream.active)
    {
        asig_sf_player_stop(&self->dsp);
    }

    return result;
}

static PyObject *SfPlayer_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    const char *path;
    Py_ssize_t size;
    PyObject *speed = NULL;
    int loop = 0, interp = 2;
    MYFLT offset = 0;
    /* Retain precision-dependent initial offset parsing. */
    static char *keywords[] = {"path", "speed", "loop", "offset", "interp", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_P__OIFI, keywords, &path, &size, &speed, &loop, &offset, &interp))
    {
        return NULL;
    }

    if ((Py_ssize_t)strlen(path) != size)
    {
        PyErr_SetString(PyExc_ValueError, "Soundfile path contains NUL characters.");
        return NULL;
    }

    SfPlayer *self = (SfPlayer *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_status status = asig_sf_player_init_from_server(&self->dsp, &((Server *)self->server)->dsp, path, NULL);
    if (sfplayer_error(status) < 0 ||
        sfplayer_error(asig_sf_player_set_interp(&self->dsp, interp)) < 0 ||
        sfplayer_error(asig_sf_player_set_offset(&self->dsp, offset)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_sf_player_set_loop(&self->dsp, loop);
    asig_sf_player_reset(&self->dsp);
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(SfPlayer_compute_next_data_frame));
    if (speed)
    {
        PyObject *result = SfPlayer_setSpeed(self, speed);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    asig_stream_start(&self->dsp.base.stream, 0, 0, 0, 0);

    return (PyObject *)self;
}

static PyObject *SfPlayer_get_speed(SfPlayer *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->speed, self->dsp.speed);
}

static int SfPlayer_set_speed(SfPlayer *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger parameters.");
        return -1;
    }

    PyObject *result = SfPlayer_setSpeed(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed parameter descriptors. */
static PyGetSetDef SfPlayer_getset[] =
{
    {"trig_stream", (getter)SfPlayer_get_trigger_stream, NULL, "Owner-backed completion view.", NULL},
    {"speed", (getter)SfPlayer_get_speed, (setter)SfPlayer_set_speed, "speed parameter.", NULL},
    {NULL}
};

/* Compatibility references; numerical values live only in the producer. */
static PyMemberDef SfPlayer_members[] =
{
    {"server", T_OBJECT_EX, offsetof(SfPlayer, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(SfPlayer, stream), READONLY, "Scheduling stream."},
    {NULL}
};

static PyMethodDef SfPlayer_methods[] =
{
    {"getChannels", (PyCFunction)SfPlayer_getChannels, METH_NOARGS, "Returns native channel count."},
    {"getServer", (PyCFunction)SfPlayer_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)SfPlayer_getStream, METH_NOARGS, "Returns stream object."},
    {"_getTriggerStream", (PyCFunction)SfPlayer_getTriggerStream, METH_NOARGS, "Returns trigger stream object."},
    {"play", (PyCFunction)SfPlayer_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)SfPlayer_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)SfPlayer_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setSound", (PyCFunction)SfPlayer_setSound, METH_VARARGS, "Sets sfplayer sound path."},
    {"setSpeed", (PyCFunction)SfPlayer_setSpeed, METH_O, "Sets sfplayer reading speed."},
    {"setLoop", (PyCFunction)SfPlayer_setLoop, METH_O, "Sets sfplayer loop mode (0 = no loop, 1 = loop)."},
    {"setOffset", (PyCFunction)SfPlayer_setOffset, METH_O, "Sets sfplayer start position."},
    {"setInterp", (PyCFunction)SfPlayer_setInterp, METH_O, "Sets sfplayer interpolation mode."},
    {NULL}  /* Sentinel */
};

static PyType_Slot SfPlayerType_slots[] = {
    {Py_tp_dealloc, SfPlayer_dealloc},
    {Py_tp_doc, "SfPlayer objects. Reads a soundfile directly from disk."},
    {Py_tp_traverse, SfPlayer_traverse},
    {Py_tp_clear, SfPlayer_clear},
    {Py_tp_methods, SfPlayer_methods},
    {Py_tp_members, SfPlayer_members},
    {Py_tp_getset, SfPlayer_getset},
    {Py_tp_new, SfPlayer_new},
    {0, NULL}
};

static PyType_Spec SfPlayerType_spec =
{
    "_pyo.SfPlayer_base",
    sizeof(SfPlayer),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    SfPlayerType_slots
};

PyTypeObject *
PyoCreateSfPlayerType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SfPlayerType_spec, NULL);
}

/************************************************************************************************/
/* Sfplay streamer object per channel */
/************************************************************************************************/
/* Python references and concrete native SfPlay state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    asig_sf_play dsp;
} SfPlay;

static void SfPlay_compute_next_data_frame(SfPlay *self)
{
    asig_sf_play_process(&self->dsp);
}

static int SfPlay_traverse(SfPlay *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);

    return 0;
}

static int SfPlay_clear(SfPlay *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_sf_play_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input);
    Py_CLEAR(self->server);

    return 0;
}

static void SfPlay_dealloc(SfPlay *self)
{
    pyo_GC_UNTRACK(self);
    SfPlay_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *SfPlay_getServer(SfPlay *self)
{
    Py_INCREF(self->server);

    return self->server;
}

static PyObject *SfPlay_getStream(SfPlay *self)
{
    Py_INCREF(self->stream);

    return (PyObject *)self->stream;
}

static PyObject *SfPlay_play(SfPlay *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *SfPlay_stop(SfPlay *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Stop(&self->dsp.base, args, kwds);

    return result;
}

static PyObject *SfPlay_setMul(SfPlay *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *SfPlay_setAdd(SfPlay *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SfPlay_setSub(SfPlay *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SfPlay_setDiv(SfPlay *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *SfPlay_multiply(SfPlay *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *SfPlay_add(SfPlay *self, PyObject *arg)
{
    ADD
}

static PyObject *SfPlay_sub(SfPlay *self, PyObject *arg)
{
    SUB
}

static PyObject *SfPlay_div(SfPlay *self, PyObject *arg)
{
    DIV
}

static PyObject *SfPlay_inplace_multiply(SfPlay *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *SfPlay_inplace_add(SfPlay *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *SfPlay_inplace_sub(SfPlay *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *SfPlay_inplace_div(SfPlay *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *SfPlay_out(SfPlay *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *SfPlay_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    int channel = 0;
    /* Channel views borrow stable raw producer output descriptors. */
    static char *keywords[] = {"mainPlayer", "chnl", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|iOO", keywords, &input, &channel, &mul, &add))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(input, PyoType_GetCurrent(PYO_RUNTIME_TYPE_SFPLAYER)))
    {
        PyErr_SetString(PyExc_TypeError, "SfPlay input must be an SfPlayer_base.");
        return NULL;
    }

    SfPlay *self = (SfPlay *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_status status = asig_sf_play_init(
        &self->dsp,
        asig_server_get_sample_rate(&((Server *)self->server)->dsp),
        asig_server_get_buffer_size(&((Server *)self->server)->dsp),
        &((SfPlayer *)input)->dsp,
        (size_t)channel,
        NULL
    );
    if (sfplayer_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Py_INCREF(input);
    self->input = input;
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(SfPlay_compute_next_data_frame));
    PyObject *values[] = {mul, add};
    PyObject *(*setters[])(SfPlay *, PyObject *) = {SfPlay_setMul, SfPlay_setAdd};
    for (int i = 0; i < 2; i++)
    {
        if (values[i])
        {
            PyObject *result = setters[i](self, values[i]);
            if (!result)
            {
                Py_DECREF(self);
                return NULL;
            }

            Py_DECREF(result);
        }
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    asig_object_play(&self->dsp.base);

    return (PyObject *)self;
}

static PyObject *SfPlay_get_mul(SfPlay *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int SfPlay_set_mul(SfPlay *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger parameters.");
        return -1;
    }

    PyObject *result = SfPlay_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SfPlay_get_add(SfPlay *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int SfPlay_set_add(SfPlay *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger parameters.");
        return -1;
    }

    PyObject *result = SfPlay_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed parameter descriptors. */
static PyGetSetDef SfPlay_getset[] =
{
    {"mul", (getter)SfPlay_get_mul, (setter)SfPlay_set_mul, "mul parameter.", NULL},
    {"add", (getter)SfPlay_get_add, (setter)SfPlay_set_add, "add parameter.", NULL},
    {NULL}
};

/* Python lifetime references exposed for compatibility. */
static PyMemberDef SfPlay_members[] =
{
    {"server", T_OBJECT_EX, offsetof(SfPlay, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(SfPlay, stream), READONLY, "Scheduling stream."},
    {NULL}
};

static PyMethodDef SfPlay_methods[] =
{
    {"getServer", (PyCFunction)SfPlay_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)SfPlay_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)SfPlay_play, METH_VARARGS | METH_KEYWORDS, "Start processing."},
    {"out", (PyCFunction)SfPlay_out, METH_VARARGS | METH_KEYWORDS, "Route channel output."},
    {"stop", (PyCFunction)SfPlay_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)SfPlay_setMul, METH_O, "Sets SfPlay mul factor."},
    {"setAdd", (PyCFunction)SfPlay_setAdd, METH_O, "Sets SfPlay add factor."},
    {"setSub", (PyCFunction)SfPlay_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)SfPlay_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

static PyType_Slot SfPlayType_slots[] = {
    {Py_tp_dealloc, SfPlay_dealloc},
    {Py_tp_doc, "SfPlay objects. Reads a channel from a soundfile directly from disk."},
    {Py_tp_traverse, SfPlay_traverse},
    {Py_tp_clear, SfPlay_clear},
    {Py_tp_methods, SfPlay_methods},
    {Py_tp_members, SfPlay_members},
    {Py_tp_getset, SfPlay_getset},
    {Py_tp_new, SfPlay_new},
    {Py_nb_add, SfPlay_add},
    {Py_nb_subtract, SfPlay_sub},
    {Py_nb_multiply, SfPlay_multiply},
    {Py_nb_true_divide, SfPlay_div},
    {Py_nb_inplace_add, SfPlay_inplace_add},
    {Py_nb_inplace_subtract, SfPlay_inplace_sub},
    {Py_nb_inplace_multiply, SfPlay_inplace_multiply},
    {Py_nb_inplace_true_divide, SfPlay_inplace_div},
    {0, NULL}
};

static PyType_Spec SfPlayType_spec =
{
    "_pyo.SfPlay_base",
    sizeof(SfPlay),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    SfPlayType_slots
};

PyTypeObject *
PyoCreateSfPlayType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SfPlayType_spec, NULL);
}

/* Python owners for a native marker producer; numerical state lives in dsp. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter speed;
    asig_sf_marker_shuffler dsp;
} SfMarkerShuffler;

static void SfMarkerShuffler_compute(SfMarkerShuffler *self)
{
    asig_status status = asig_sf_marker_shuffler_prepare(&self->dsp);
    if (status != ASIG_OK)
    {
        memset(self->dsp.base.samples,0,(size_t)self->dsp.base.bufsize*self->dsp.base.output_count*sizeof(asig_sample));
        return;
    }

    status = asig_sf_marker_shuffler_process(&self->dsp);
    if (status != ASIG_OK && status != ASIG_INVALID_ARGUMENT)
    {
        sfplayer_error(status);
        PyErr_WriteUnraisable((PyObject *)self);
    }
}

static int SfMarkerShuffler_traverse(SfMarkerShuffler *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->speed.object);
    Py_VISIT(self->speed.stream);

    return 0;
}

static int SfMarkerShuffler_clear(SfMarkerShuffler *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_sf_marker_shuffler_destroy(&self->dsp);
    Asig_ClearParameter(&self->speed);
    Py_CLEAR(self->server);

    return 0;
}

static void SfMarkerShuffler_dealloc(SfMarkerShuffler *self)
{
    pyo_GC_UNTRACK(self);
    SfMarkerShuffler_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *SfMarkerShuffler_getServer(SfMarkerShuffler *self)
{

    return Py_NewRef(self->server);
}

static PyObject *SfMarkerShuffler_getStream(SfMarkerShuffler *self)
{

    return Py_NewRef(self->stream);
}

static PyObject *SfMarkerShuffler_play(SfMarkerShuffler *self, PyObject *args, PyObject *kwds)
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

static PyObject *SfMarkerShuffler_out(SfMarkerShuffler *self, PyObject *args, PyObject *kwds)
{
    return Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        1
    );
}

static PyObject *SfMarkerShuffler_stop(SfMarkerShuffler *self, PyObject *args, PyObject *kwds)
{

    return Asig_StopStream(&self->dsp.base.stream,self->dsp.base.sr,self->dsp.base.bufsize,args,kwds);
}

static PyObject *SfMarkerShuffler_getMarkers(SfMarkerShuffler *self)
{
    PyObject *markers = PyList_New(self->dsp.markers_size);
    if (!markers)
    {
        return NULL;
    }

    for (int i = 0; i < self->dsp.markers_size; i++)
    {
        PyObject *value = PyLong_FromDouble(self->dsp.markers[i]);
        if (!value)
        {
            Py_DECREF(markers);
            return NULL;
        }

        PyList_SET_ITEM(markers,i,value);
    }

    return markers;
}

static PyObject *SfMarkerShuffler_getChannels(SfMarkerShuffler *self)
{

    return PyLong_FromSize_t(self->dsp.base.output_count);
}

static PyObject *SfMarkerShuffler_setInterp(SfMarkerShuffler *self, PyObject *arg)
{
    PyObject *number = PyNumber_Long(arg);
    if (!number)
    {
        return NULL;
    }

    long mode = PyLong_AsLong(number);
    Py_DECREF(number);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (mode < 0 || mode > 4)
    {
        PyErr_SetString(PyExc_ValueError,"Invalid interpolation mode.");
        return NULL;
    }

    if (sfplayer_error(asig_sf_marker_shuffler_set_interp(&self->dsp,(int)mode)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static void SfMarkerShuffler_apply_speed(void *object, double value, const asig_stream *source)
{
    sfplayer_error(asig_sf_marker_shuffler_set_speed(object,value,source));
}

static PyObject *SfMarkerShuffler_setSpeed(SfMarkerShuffler *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->speed,SfMarkerShuffler_apply_speed,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *SfMarkerShuffler_get_speed(SfMarkerShuffler *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->speed,self->dsp.speed);
}

static int SfMarkerShuffler_set_speed(SfMarkerShuffler *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete marker controls.");
        return -1;
    }

    PyObject *result = SfMarkerShuffler_setSpeed(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SfMarkerShuffler_setRandomType(SfMarkerShuffler *self, PyObject *args, PyObject *kwds)
{
    int distribution = 0;
    MYFLT parameter = .5;
    /* Existing distribution keyword names and sample-precision parameter parsing. */
    static char *keywords[] = {"dist","x",NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,TYPE__IF,keywords,&distribution,&parameter))
    {
        return NULL;
    }

    if (sfplayer_error(asig_sf_marker_shuffler_set_random_type(&self->dsp,distribution,parameter)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *SfMarkerShuffler_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    const char *path;
    Py_ssize_t path_size;
    PyObject *speed = NULL;
    int interp = 2;
    /* Public constructor keyword order. */
    static char *keywords[] = {"path","speed","interp",NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"s#|Oi",keywords,&path,&path_size,&speed,&interp))
    {
        return NULL;
    }

    if ((size_t)path_size != strlen(path))
    {
        PyErr_SetString(PyExc_ValueError,"Path contains NUL characters.");
        return NULL;
    }

    SfMarkerShuffler *self = (SfMarkerShuffler *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (sfplayer_error(
        asig_sf_marker_shuffler_init_from_server(&self->dsp,&((Server *)self->server)->dsp,path,NULL)
    ) < 0 ||
        sfplayer_error(asig_sf_marker_shuffler_set_interp(&self->dsp,interp)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (speed)
    {
        PyObject *result = SfMarkerShuffler_setSpeed(self,speed);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(SfMarkerShuffler_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        Py_DECREF(self);
        return NULL;
    }

    Server_generateSeed((Server *)self->server,SFMARKERSHUFFLER_ID);
    asig_sf_marker_shuffler_set_random_state(&self->dsp,&state->rand_seed);

    return (PyObject *)self;
}

/* Checked control properties. */
static PyGetSetDef SfMarkerShuffler_getset[] = {
    {"speed",(getter)SfMarkerShuffler_get_speed,(setter)SfMarkerShuffler_set_speed,NULL,NULL},
    {NULL}
};

/* Immutable Python stream identities. */
static PyMemberDef SfMarkerShuffler_members[] = {
    {"server",T_OBJECT_EX,offsetof(SfMarkerShuffler,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(SfMarkerShuffler,stream),READONLY,"stream."},
    {NULL}
};

/* Public scheduling, marker and control methods. */
static PyMethodDef SfMarkerShuffler_methods[] = {
    {"getServer",(PyCFunction)SfMarkerShuffler_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)SfMarkerShuffler_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)SfMarkerShuffler_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"out",(PyCFunction)SfMarkerShuffler_out,METH_VARARGS | METH_KEYWORDS,"out."},
    {"stop",(PyCFunction)SfMarkerShuffler_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"getMarkers",(PyCFunction)SfMarkerShuffler_getMarkers,METH_NOARGS,"getMarkers."},
    {"getChannels",(PyCFunction)SfMarkerShuffler_getChannels,METH_NOARGS,"getChannels."},
    {"setInterp",(PyCFunction)SfMarkerShuffler_setInterp,METH_O,"setInterp."},
    {"setSpeed",(PyCFunction)SfMarkerShuffler_setSpeed,METH_O,"setSpeed."},
    {"setRandomType",(PyCFunction)SfMarkerShuffler_setRandomType,METH_VARARGS | METH_KEYWORDS,"setRandomType."},
    {NULL}
};

/* Runtime-specific heap type slots. */
static PyType_Slot SfMarkerShufflerType_slots[] = {
    {Py_tp_dealloc,SfMarkerShuffler_dealloc},
    {Py_tp_traverse,SfMarkerShuffler_traverse},
    {Py_tp_clear,SfMarkerShuffler_clear},
    {Py_tp_methods,SfMarkerShuffler_methods},
    {Py_tp_members,SfMarkerShuffler_members},
    {Py_tp_getset,SfMarkerShuffler_getset},
    {Py_tp_new,SfMarkerShuffler_new},
    {Py_tp_doc,"SfMarkerShuffler native file producer."},
    {0,NULL}
};

/* Public type name and GC ownership flags. */
static PyType_Spec SfMarkerShufflerType_spec = {
    "_pyo.SfMarkerShuffler_base",
    sizeof(SfMarkerShuffler),
    0,
    Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE|Py_TPFLAGS_HAVE_GC,
    SfMarkerShufflerType_slots,
};

PyTypeObject *PyoCreateSfMarkerShufflerType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&SfMarkerShufflerType_spec,NULL);
}

typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    asig_sf_marker_shuffle dsp;
} SfMarkerShuffle;

static void SfMarkerShuffle_compute_next_data_frame(SfMarkerShuffle *self)
{
    asig_sf_marker_shuffle_process(&self->dsp);
}

static int SfMarkerShuffle_traverse(SfMarkerShuffle *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);

    return 0;
}

static int SfMarkerShuffle_clear(SfMarkerShuffle *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_sf_marker_shuffle_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input);
    Py_CLEAR(self->server);

    return 0;
}

static void SfMarkerShuffle_dealloc(SfMarkerShuffle *self)
{
    pyo_GC_UNTRACK(self);
    SfMarkerShuffle_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *SfMarkerShuffle_getServer(SfMarkerShuffle *self)
{
    Py_INCREF(self->server);

    return self->server;
}

static PyObject *SfMarkerShuffle_getStream(SfMarkerShuffle *self)
{
    Py_INCREF(self->stream);

    return (PyObject *)self->stream;
}

static PyObject *SfMarkerShuffle_play(SfMarkerShuffle *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *SfMarkerShuffle_stop(SfMarkerShuffle *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Stop(&self->dsp.base, args, kwds);

    return result;
}

static PyObject *SfMarkerShuffle_setMul(SfMarkerShuffle *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *SfMarkerShuffle_setAdd(SfMarkerShuffle *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SfMarkerShuffle_setSub(SfMarkerShuffle *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SfMarkerShuffle_setDiv(SfMarkerShuffle *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *SfMarkerShuffle_multiply(SfMarkerShuffle *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *SfMarkerShuffle_add(SfMarkerShuffle *self, PyObject *arg)
{
    ADD
}

static PyObject *SfMarkerShuffle_sub(SfMarkerShuffle *self, PyObject *arg)
{
    SUB
}

static PyObject *SfMarkerShuffle_div(SfMarkerShuffle *self, PyObject *arg)
{
    DIV
}

static PyObject *SfMarkerShuffle_inplace_multiply(SfMarkerShuffle *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *SfMarkerShuffle_inplace_add(SfMarkerShuffle *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *SfMarkerShuffle_inplace_sub(SfMarkerShuffle *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *SfMarkerShuffle_inplace_div(SfMarkerShuffle *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *SfMarkerShuffle_out(SfMarkerShuffle *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *SfMarkerShuffle_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    int channel = 0;
    /* Channel views borrow stable raw producer output descriptors. */
    static char *keywords[] = {"mainPlayer", "chnl", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|iOO", keywords, &input, &channel, &mul, &add))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(input, PyoType_GetCurrent(PYO_RUNTIME_TYPE_SFMARKERSHUFFLER)))
    {
        PyErr_SetString(PyExc_TypeError, "SfMarkerShuffle input must be an SfMarkerShuffler_base.");
        return NULL;
    }

    SfMarkerShuffle *self = (SfMarkerShuffle *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_status status = asig_sf_marker_shuffle_init(
        &self->dsp,
        asig_server_get_sample_rate(&((Server *)self->server)->dsp),
        asig_server_get_buffer_size(&((Server *)self->server)->dsp),
        &((SfMarkerShuffler *)input)->dsp,
        (size_t)channel,
        NULL
    );
    if (sfplayer_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Py_INCREF(input);
    self->input = input;
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(SfMarkerShuffle_compute_next_data_frame));
    PyObject *values[] = {mul, add};
    PyObject *(*setters[])(SfMarkerShuffle *, PyObject *) = {SfMarkerShuffle_setMul, SfMarkerShuffle_setAdd};
    for (int i = 0; i < 2; i++)
    {
        if (values[i])
        {
            PyObject *result = setters[i](self, values[i]);
            if (!result)
            {
                Py_DECREF(self);
                return NULL;
            }

            Py_DECREF(result);
        }
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

static PyObject *SfMarkerShuffle_get_mul(SfMarkerShuffle *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int SfMarkerShuffle_set_mul(SfMarkerShuffle *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger parameters.");
        return -1;
    }

    PyObject *result = SfMarkerShuffle_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SfMarkerShuffle_get_add(SfMarkerShuffle *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int SfMarkerShuffle_set_add(SfMarkerShuffle *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger parameters.");
        return -1;
    }

    PyObject *result = SfMarkerShuffle_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed parameter descriptors. */
static PyGetSetDef SfMarkerShuffle_getset[] =
{
    {"mul", (getter)SfMarkerShuffle_get_mul, (setter)SfMarkerShuffle_set_mul, "mul parameter.", NULL},
    {"add", (getter)SfMarkerShuffle_get_add, (setter)SfMarkerShuffle_set_add, "add parameter.", NULL},
    {NULL}
};

/* Python lifetime references exposed for compatibility. */
static PyMemberDef SfMarkerShuffle_members[] =
{
    {"server", T_OBJECT_EX, offsetof(SfMarkerShuffle, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(SfMarkerShuffle, stream), READONLY, "Scheduling stream."},
    {"mainPlayer",T_OBJECT_EX,offsetof(SfMarkerShuffle,input),READONLY,"Retained producer."},
    {NULL}
};

static PyMethodDef SfMarkerShuffle_methods[] =
{
    {"getServer", (PyCFunction)SfMarkerShuffle_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)SfMarkerShuffle_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)SfMarkerShuffle_play, METH_VARARGS | METH_KEYWORDS, "Start processing."},
    {"out", (PyCFunction)SfMarkerShuffle_out, METH_VARARGS | METH_KEYWORDS, "Route channel output."},
    {"stop", (PyCFunction)SfMarkerShuffle_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)SfMarkerShuffle_setMul, METH_O, "Sets SfMarkerShuffle mul factor."},
    {"setAdd", (PyCFunction)SfMarkerShuffle_setAdd, METH_O, "Sets SfMarkerShuffle add factor."},
    {"setSub", (PyCFunction)SfMarkerShuffle_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)SfMarkerShuffle_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

static PyType_Slot SfMarkerShuffleType_slots[] = {
    {Py_tp_dealloc, SfMarkerShuffle_dealloc},
    {Py_tp_doc, "SfMarkerShuffle objects. Reads a channel from a soundfile directly from disk."},
    {Py_tp_traverse, SfMarkerShuffle_traverse},
    {Py_tp_clear, SfMarkerShuffle_clear},
    {Py_tp_methods, SfMarkerShuffle_methods},
    {Py_tp_members, SfMarkerShuffle_members},
    {Py_tp_getset, SfMarkerShuffle_getset},
    {Py_tp_new, SfMarkerShuffle_new},
    {Py_nb_add, SfMarkerShuffle_add},
    {Py_nb_subtract, SfMarkerShuffle_sub},
    {Py_nb_multiply, SfMarkerShuffle_multiply},
    {Py_nb_true_divide, SfMarkerShuffle_div},
    {Py_nb_inplace_add, SfMarkerShuffle_inplace_add},
    {Py_nb_inplace_subtract, SfMarkerShuffle_inplace_sub},
    {Py_nb_inplace_multiply, SfMarkerShuffle_inplace_multiply},
    {Py_nb_inplace_true_divide, SfMarkerShuffle_inplace_div},
    {0, NULL}
};

static PyType_Spec SfMarkerShuffleType_spec =
{
    "_pyo.SfMarkerShuffle_base",
    sizeof(SfMarkerShuffle),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    SfMarkerShuffleType_slots
};

PyTypeObject *
PyoCreateSfMarkerShuffleType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SfMarkerShuffleType_spec, NULL);
}

/* Python owners for a native marker producer; numerical state lives in dsp. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter speed;
    AsigParameter mark;
    asig_sf_marker_looper dsp;
} SfMarkerLooper;

static void SfMarkerLooper_compute(SfMarkerLooper *self)
{
    asig_status status = asig_sf_marker_looper_prepare(&self->dsp);
    if (status != ASIG_OK)
    {
        memset(self->dsp.base.samples,0,(size_t)self->dsp.base.bufsize*self->dsp.base.output_count*sizeof(asig_sample));
        return;
    }

    status = asig_sf_marker_looper_process(&self->dsp);
    if (status != ASIG_OK && status != ASIG_INVALID_ARGUMENT)
    {
        sfplayer_error(status);
        PyErr_WriteUnraisable((PyObject *)self);
    }
}

static int SfMarkerLooper_traverse(SfMarkerLooper *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->speed.object);
    Py_VISIT(self->speed.stream);
    Py_VISIT(self->mark.object);
    Py_VISIT(self->mark.stream);

    return 0;
}

static int SfMarkerLooper_clear(SfMarkerLooper *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_sf_marker_looper_destroy(&self->dsp);
    Asig_ClearParameter(&self->speed);
    Asig_ClearParameter(&self->mark);
    Py_CLEAR(self->server);

    return 0;
}

static void SfMarkerLooper_dealloc(SfMarkerLooper *self)
{
    pyo_GC_UNTRACK(self);
    SfMarkerLooper_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *SfMarkerLooper_getServer(SfMarkerLooper *self)
{

    return Py_NewRef(self->server);
}

static PyObject *SfMarkerLooper_getStream(SfMarkerLooper *self)
{

    return Py_NewRef(self->stream);
}

static PyObject *SfMarkerLooper_play(SfMarkerLooper *self, PyObject *args, PyObject *kwds)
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

static PyObject *SfMarkerLooper_out(SfMarkerLooper *self, PyObject *args, PyObject *kwds)
{
    return Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        1
    );
}

static PyObject *SfMarkerLooper_stop(SfMarkerLooper *self, PyObject *args, PyObject *kwds)
{

    return Asig_StopStream(&self->dsp.base.stream,self->dsp.base.sr,self->dsp.base.bufsize,args,kwds);
}

static PyObject *SfMarkerLooper_getMarkers(SfMarkerLooper *self)
{
    PyObject *markers = PyList_New(self->dsp.markers_size);
    if (!markers)
    {
        return NULL;
    }

    for (int i = 0; i < self->dsp.markers_size; i++)
    {
        PyObject *value = PyLong_FromDouble(self->dsp.markers[i]);
        if (!value)
        {
            Py_DECREF(markers);
            return NULL;
        }

        PyList_SET_ITEM(markers,i,value);
    }

    return markers;
}

static PyObject *SfMarkerLooper_getChannels(SfMarkerLooper *self)
{

    return PyLong_FromSize_t(self->dsp.base.output_count);
}

static PyObject *SfMarkerLooper_setInterp(SfMarkerLooper *self, PyObject *arg)
{
    PyObject *number = PyNumber_Long(arg);
    if (!number)
    {
        return NULL;
    }

    long mode = PyLong_AsLong(number);
    Py_DECREF(number);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (mode < 0 || mode > 4)
    {
        PyErr_SetString(PyExc_ValueError,"Invalid interpolation mode.");
        return NULL;
    }

    if (sfplayer_error(asig_sf_marker_looper_set_interp(&self->dsp,(int)mode)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static void SfMarkerLooper_apply_speed(void *object, double value, const asig_stream *source)
{
    sfplayer_error(asig_sf_marker_looper_set_speed(object,value,source));
}

static PyObject *SfMarkerLooper_setSpeed(SfMarkerLooper *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->speed,SfMarkerLooper_apply_speed,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *SfMarkerLooper_get_speed(SfMarkerLooper *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->speed,self->dsp.speed);
}

static int SfMarkerLooper_set_speed(SfMarkerLooper *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete marker controls.");
        return -1;
    }

    PyObject *result = SfMarkerLooper_setSpeed(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void SfMarkerLooper_apply_mark(void *object, double value, const asig_stream *source)
{
    sfplayer_error(asig_sf_marker_looper_set_mark(object,value,source));
}

static PyObject *SfMarkerLooper_setMark(SfMarkerLooper *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->mark,SfMarkerLooper_apply_mark,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *SfMarkerLooper_get_mark(SfMarkerLooper *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mark,self->dsp.mark);
}

static int SfMarkerLooper_set_mark(SfMarkerLooper *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete marker controls.");
        return -1;
    }

    PyObject *result = SfMarkerLooper_setMark(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SfMarkerLooper_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    const char *path;
    Py_ssize_t path_size;
    PyObject *speed = NULL;
    PyObject *mark = NULL;
    int interp = 2;
    /* Public constructor keyword order. */
    static char *keywords[] = {"path","speed","mark","interp",NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"s#|OOi",keywords,&path,&path_size,&speed,&mark,&interp))
    {
        return NULL;
    }

    if ((size_t)path_size != strlen(path))
    {
        PyErr_SetString(PyExc_ValueError,"Path contains NUL characters.");
        return NULL;
    }

    SfMarkerLooper *self = (SfMarkerLooper *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (sfplayer_error(
        asig_sf_marker_looper_init_from_server(&self->dsp,&((Server *)self->server)->dsp,path,NULL)
    ) < 0 ||
        sfplayer_error(asig_sf_marker_looper_set_interp(&self->dsp,interp)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (speed)
    {
        PyObject *result = SfMarkerLooper_setSpeed(self,speed);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (mark)
    {
        PyObject *result = SfMarkerLooper_setMark(self,mark);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(SfMarkerLooper_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        Py_DECREF(self);
        return NULL;
    }

    Server_generateSeed((Server *)self->server,SFMARKERLOOPER_ID);
    (void)state;

    return (PyObject *)self;
}

/* Checked control properties. */
static PyGetSetDef SfMarkerLooper_getset[] = {
    {"speed",(getter)SfMarkerLooper_get_speed,(setter)SfMarkerLooper_set_speed,NULL,NULL},
    {"mark",(getter)SfMarkerLooper_get_mark,(setter)SfMarkerLooper_set_mark,NULL,NULL},
    {NULL}
};

/* Immutable Python stream identities. */
static PyMemberDef SfMarkerLooper_members[] = {
    {"server",T_OBJECT_EX,offsetof(SfMarkerLooper,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(SfMarkerLooper,stream),READONLY,"stream."},
    {NULL}
};

/* Public scheduling, marker and control methods. */
static PyMethodDef SfMarkerLooper_methods[] = {
    {"getServer",(PyCFunction)SfMarkerLooper_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)SfMarkerLooper_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)SfMarkerLooper_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"out",(PyCFunction)SfMarkerLooper_out,METH_VARARGS | METH_KEYWORDS,"out."},
    {"stop",(PyCFunction)SfMarkerLooper_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"getMarkers",(PyCFunction)SfMarkerLooper_getMarkers,METH_NOARGS,"getMarkers."},
    {"getChannels",(PyCFunction)SfMarkerLooper_getChannels,METH_NOARGS,"getChannels."},
    {"setInterp",(PyCFunction)SfMarkerLooper_setInterp,METH_O,"setInterp."},
    {"setSpeed",(PyCFunction)SfMarkerLooper_setSpeed,METH_O,"setSpeed."},
    {"setMark",(PyCFunction)SfMarkerLooper_setMark,METH_O,"setMark."},
    {NULL}
};

/* Runtime-specific heap type slots. */
static PyType_Slot SfMarkerLooperType_slots[] = {
    {Py_tp_dealloc,SfMarkerLooper_dealloc},
    {Py_tp_traverse,SfMarkerLooper_traverse},
    {Py_tp_clear,SfMarkerLooper_clear},
    {Py_tp_methods,SfMarkerLooper_methods},
    {Py_tp_members,SfMarkerLooper_members},
    {Py_tp_getset,SfMarkerLooper_getset},
    {Py_tp_new,SfMarkerLooper_new},
    {Py_tp_doc,"SfMarkerLooper native file producer."},
    {0,NULL}
};

/* Public type name and GC ownership flags. */
static PyType_Spec SfMarkerLooperType_spec = {
    "_pyo.SfMarkerLooper_base",
    sizeof(SfMarkerLooper),
    0,
    Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE|Py_TPFLAGS_HAVE_GC,
    SfMarkerLooperType_slots,
};

PyTypeObject *PyoCreateSfMarkerLooperType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&SfMarkerLooperType_spec,NULL);
}

typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    asig_sf_marker_loop dsp;
} SfMarkerLoop;

static void SfMarkerLoop_compute_next_data_frame(SfMarkerLoop *self)
{
    asig_sf_marker_loop_process(&self->dsp);
}

static int SfMarkerLoop_traverse(SfMarkerLoop *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);

    return 0;
}

static int SfMarkerLoop_clear(SfMarkerLoop *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_sf_marker_loop_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input);
    Py_CLEAR(self->server);

    return 0;
}

static void SfMarkerLoop_dealloc(SfMarkerLoop *self)
{
    pyo_GC_UNTRACK(self);
    SfMarkerLoop_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *SfMarkerLoop_getServer(SfMarkerLoop *self)
{
    Py_INCREF(self->server);

    return self->server;
}

static PyObject *SfMarkerLoop_getStream(SfMarkerLoop *self)
{
    Py_INCREF(self->stream);

    return (PyObject *)self->stream;
}

static PyObject *SfMarkerLoop_play(SfMarkerLoop *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *SfMarkerLoop_stop(SfMarkerLoop *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Stop(&self->dsp.base, args, kwds);

    return result;
}

static PyObject *SfMarkerLoop_setMul(SfMarkerLoop *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *SfMarkerLoop_setAdd(SfMarkerLoop *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SfMarkerLoop_setSub(SfMarkerLoop *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SfMarkerLoop_setDiv(SfMarkerLoop *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *SfMarkerLoop_multiply(SfMarkerLoop *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *SfMarkerLoop_add(SfMarkerLoop *self, PyObject *arg)
{
    ADD
}

static PyObject *SfMarkerLoop_sub(SfMarkerLoop *self, PyObject *arg)
{
    SUB
}

static PyObject *SfMarkerLoop_div(SfMarkerLoop *self, PyObject *arg)
{
    DIV
}

static PyObject *SfMarkerLoop_inplace_multiply(SfMarkerLoop *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *SfMarkerLoop_inplace_add(SfMarkerLoop *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *SfMarkerLoop_inplace_sub(SfMarkerLoop *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *SfMarkerLoop_inplace_div(SfMarkerLoop *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *SfMarkerLoop_out(SfMarkerLoop *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *SfMarkerLoop_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    int channel = 0;
    /* Channel views borrow stable raw producer output descriptors. */
    static char *keywords[] = {"mainPlayer", "chnl", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|iOO", keywords, &input, &channel, &mul, &add))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(input, PyoType_GetCurrent(PYO_RUNTIME_TYPE_SFMARKERLOOPER)))
    {
        PyErr_SetString(PyExc_TypeError, "SfMarkerLoop input must be an SfMarkerLooper_base.");
        return NULL;
    }

    SfMarkerLoop *self = (SfMarkerLoop *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_status status = asig_sf_marker_loop_init(
        &self->dsp,
        asig_server_get_sample_rate(&((Server *)self->server)->dsp),
        asig_server_get_buffer_size(&((Server *)self->server)->dsp),
        &((SfMarkerLooper *)input)->dsp,
        (size_t)channel,
        NULL
    );
    if (sfplayer_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Py_INCREF(input);
    self->input = input;
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(SfMarkerLoop_compute_next_data_frame));
    PyObject *values[] = {mul, add};
    PyObject *(*setters[])(SfMarkerLoop *, PyObject *) = {SfMarkerLoop_setMul, SfMarkerLoop_setAdd};
    for (int i = 0; i < 2; i++)
    {
        if (values[i])
        {
            PyObject *result = setters[i](self, values[i]);
            if (!result)
            {
                Py_DECREF(self);
                return NULL;
            }

            Py_DECREF(result);
        }
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

static PyObject *SfMarkerLoop_get_mul(SfMarkerLoop *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int SfMarkerLoop_set_mul(SfMarkerLoop *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger parameters.");
        return -1;
    }

    PyObject *result = SfMarkerLoop_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SfMarkerLoop_get_add(SfMarkerLoop *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int SfMarkerLoop_set_add(SfMarkerLoop *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger parameters.");
        return -1;
    }

    PyObject *result = SfMarkerLoop_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed parameter descriptors. */
static PyGetSetDef SfMarkerLoop_getset[] =
{
    {"mul", (getter)SfMarkerLoop_get_mul, (setter)SfMarkerLoop_set_mul, "mul parameter.", NULL},
    {"add", (getter)SfMarkerLoop_get_add, (setter)SfMarkerLoop_set_add, "add parameter.", NULL},
    {NULL}
};

/* Python lifetime references exposed for compatibility. */
static PyMemberDef SfMarkerLoop_members[] =
{
    {"server", T_OBJECT_EX, offsetof(SfMarkerLoop, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(SfMarkerLoop, stream), READONLY, "Scheduling stream."},
    {"mainPlayer",T_OBJECT_EX,offsetof(SfMarkerLoop,input),READONLY,"Retained producer."},
    {NULL}
};

static PyMethodDef SfMarkerLoop_methods[] =
{
    {"getServer", (PyCFunction)SfMarkerLoop_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)SfMarkerLoop_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)SfMarkerLoop_play, METH_VARARGS | METH_KEYWORDS, "Start processing."},
    {"out", (PyCFunction)SfMarkerLoop_out, METH_VARARGS | METH_KEYWORDS, "Route channel output."},
    {"stop", (PyCFunction)SfMarkerLoop_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)SfMarkerLoop_setMul, METH_O, "Sets SfMarkerLoop mul factor."},
    {"setAdd", (PyCFunction)SfMarkerLoop_setAdd, METH_O, "Sets SfMarkerLoop add factor."},
    {"setSub", (PyCFunction)SfMarkerLoop_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)SfMarkerLoop_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

static PyType_Slot SfMarkerLoopType_slots[] = {
    {Py_tp_dealloc, SfMarkerLoop_dealloc},
    {Py_tp_doc, "SfMarkerLoop objects. Reads a channel from a soundfile directly from disk."},
    {Py_tp_traverse, SfMarkerLoop_traverse},
    {Py_tp_clear, SfMarkerLoop_clear},
    {Py_tp_methods, SfMarkerLoop_methods},
    {Py_tp_members, SfMarkerLoop_members},
    {Py_tp_getset, SfMarkerLoop_getset},
    {Py_tp_new, SfMarkerLoop_new},
    {Py_nb_add, SfMarkerLoop_add},
    {Py_nb_subtract, SfMarkerLoop_sub},
    {Py_nb_multiply, SfMarkerLoop_multiply},
    {Py_nb_true_divide, SfMarkerLoop_div},
    {Py_nb_inplace_add, SfMarkerLoop_inplace_add},
    {Py_nb_inplace_subtract, SfMarkerLoop_inplace_sub},
    {Py_nb_inplace_multiply, SfMarkerLoop_inplace_multiply},
    {Py_nb_inplace_true_divide, SfMarkerLoop_inplace_div},
    {0, NULL}
};

static PyType_Spec SfMarkerLoopType_spec =
{
    "_pyo.SfMarkerLoop_base",
    sizeof(SfMarkerLoop),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    SfMarkerLoopType_slots
};

PyTypeObject *
PyoCreateSfMarkerLoopType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SfMarkerLoopType_spec, NULL);
}
