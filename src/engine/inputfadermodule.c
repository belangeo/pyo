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
#include "dummymodule.h"
#include "structmember.h"

#include <stdint.h>

/* Python source/server ownership and concrete native crossfader. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PyObject *inputs[2];
    Stream *input_streams[2];
    asig_input_fader dsp;
} InputFader;

static void InputFader_compute_next_data_frame(InputFader *self)
{
    asig_input_fader_process(&self->dsp);
}

static int InputFader_traverse(InputFader *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    for (int slot = 0; slot < 2; slot++)
    {
        Py_VISIT(self->inputs[slot]);
        Py_VISIT(self->input_streams[slot]);
    }

    return 0;
}

static int InputFader_clear(InputFader *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_input_fader_destroy(&self->dsp);
    for (int slot = 0; slot < 2; slot++)
    {
        Py_CLEAR(self->input_streams[slot]);
        Py_CLEAR(self->inputs[slot]);
    }

    Py_CLEAR(self->server);

    return 0;
}

static void InputFader_dealloc(InputFader *self)
{
    pyo_GC_UNTRACK(self);
    InputFader_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

/* Publish both new references before releasing providers that may run Python finalizers. */
static void InputFader_commit_source(InputFader *self, int slot, PyObject *input, Stream *stream)
{
    PyObject *previous_input = self->inputs[slot];
    Stream *previous_stream = self->input_streams[slot];
    self->inputs[slot] = Py_NewRef(input);
    self->input_streams[slot] = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);
}

static PyObject *InputFader_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    /* Supported constructor keywords. */
    static char *keywords[] = {"input", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O", keywords, &input))
    {
        return NULL;
    }

    InputFader *self = (InputFader *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input_streams[0] = Asig_GetStream(input, asig_server_get_buffer_size(server));
    if (!self->input_streams[0])
    {
        Py_DECREF(self);

        return NULL;
    }

    self->inputs[0] = Py_NewRef(input);
    asig_status status = asig_input_fader_init_from_server(&self->dsp, server, self->input_streams[0]->core, NULL);
    if (status != ASIG_OK)
    {
        if (status == ASIG_OUT_OF_MEMORY)
        {
            PyErr_NoMemory();
        }
        else
        {
            PyErr_SetString(PyExc_ValueError, "Invalid InputFader configuration.");
        }

        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(InputFader_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

static PyObject *InputFader_setInput(InputFader *self, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    MYFLT fade_time = self->dsp.fade_time;
    /* Omitted duration reuses the effective native duration, including the zero-time fallback. */
    static char *keywords[] = {"input", "fadetime", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_O_F, keywords, &input, &fade_time))
    {
        return NULL;
    }

    Stream *source = Asig_GetStream(input, self->dsp.base.bufsize);
    if (!source)
    {
        return NULL;
    }

    if (asig_input_fader_set_input(&self->dsp, source->core, fade_time) != ASIG_OK)
    {
        Py_DECREF(source);
        PyErr_SetString(PyExc_ValueError, "Invalid InputFader source.");

        return NULL;
    }

    InputFader_commit_source(self, self->dsp.switcher, input, source);
    Py_RETURN_NONE;
}

static PyObject *InputFader_get_source(InputFader *self, void *closure)
{
    int slot = (int)(intptr_t)closure;
    if (!self->inputs[slot])
    {
        return PyFloat_FromDouble(0);
    }

    return Py_NewRef(self->inputs[slot]);
}

static int InputFader_set_source(InputFader *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete an InputFader source.");

        return -1;
    }

    int slot = (int)(intptr_t)closure;
    Stream *source = Asig_GetStream(value, self->dsp.base.bufsize);
    if (!source)
    {
        return -1;
    }

    if (asig_input_fader_set_source(&self->dsp, slot, source->core) != ASIG_OK)
    {
        Py_DECREF(source);
        PyErr_SetString(PyExc_ValueError, "Invalid InputFader source.");

        return -1;
    }

    InputFader_commit_source(self, slot, value, source);

    return 0;
}

static PyObject *InputFader_getServer(InputFader *self)
{
    GET_SERVER
}

static PyObject *InputFader_getStream(InputFader *self)
{
    GET_STREAM
}

static PyObject *InputFader_play(InputFader *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *InputFader_out(InputFader *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *InputFader_stop(InputFader *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

/* Immutable stream/server identities; source slots are checked native-backed properties. */
static PyMemberDef InputFader_members[] = {
    {"server", T_OBJECT_EX, offsetof(InputFader, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(InputFader, stream), READONLY, "Stream object."},
    {NULL}
};

/* Explicit slot assignment preserves fade direction and progress. */
static PyGetSetDef InputFader_getset[] = {
    {"input1", (getter)InputFader_get_source, (setter)InputFader_set_source, "First source.", (void *)0},
    {"input2", (getter)InputFader_get_source, (setter)InputFader_set_source, "Second source.", (void *)1},
    {NULL}
};

/* Crossfade control and native scheduling methods. */
static PyMethodDef InputFader_methods[] =
{
    {"getServer", (PyCFunction)InputFader_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)InputFader_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)InputFader_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)InputFader_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setInput", (PyCFunction)InputFader_setInput, METH_VARARGS | METH_KEYWORDS, "Crossfade between current stream and given stream."},
    {"stop", (PyCFunction)InputFader_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {NULL}  /* Sentinel */
};

/* Python crossfader lifecycle and metadata. */
static PyType_Slot InputFaderType_slots[] =
{
    {Py_tp_dealloc, InputFader_dealloc},
    {Py_tp_doc, "InputFader objects. Generates a crossfade between current input sound stream and new input sound stream."},
    {Py_tp_traverse, InputFader_traverse},
    {Py_tp_clear, InputFader_clear},
    {Py_tp_methods, InputFader_methods},
    {Py_tp_members, InputFader_members},
    {Py_tp_getset, InputFader_getset},
    {Py_tp_new, InputFader_new},
    {0, NULL}
};

/* Public extension type identity. */
static PyType_Spec InputFaderType_spec =
{
    "_pyo.InputFader_base",
    sizeof(InputFader),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    InputFaderType_slots
};

PyTypeObject *PyoCreateInputFaderType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &InputFaderType_spec, NULL);
}
