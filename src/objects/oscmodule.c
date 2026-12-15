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
#include "osc.h"

#include <limits.h>
#include <string.h>

/* Translate native construction errors at the Python boundary. */
static int osc_error(asig_status status)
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
        PyErr_SetString(PyExc_OSError, "Unable to open or poll the OSC UDP socket.");
    }
    else
    {
        PyErr_SetString(PyExc_ValueError, "Invalid OSC configuration or connection.");
    }

    return -1;
}

/* Python lifetime references around the native shared UDP receiver. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    asig_osc_receiver dsp;
} OscReceiver;

static void OscReceiver_compute_next_data_frame(OscReceiver *self)
{
    asig_status status = asig_osc_receiver_process(&self->dsp);
    if (osc_error(status) < 0)
    {
        PyErr_Print();
    }
}

static int OscReceiver_traverse(OscReceiver *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);

    return 0;
}

static int OscReceiver_clear(OscReceiver *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_osc_receiver_destroy(&self->dsp);
    Py_CLEAR(self->server);

    return 0;
}

static void OscReceiver_dealloc(OscReceiver *self)
{
    pyo_GC_UNTRACK(self);
    OscReceiver_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

/* Validate complete Python strings before passing NUL-terminated paths to native code. */
static const char *osc_path(PyObject *object)
{
    Py_ssize_t size;
    const char *path = PyUnicode_AsUTF8AndSize(object, &size);
    if (!path)
    {
        return NULL;
    }

    if (size == 0 || path[0] != '/' || (Py_ssize_t)strlen(path) != size)
    {
        PyErr_SetString(PyExc_ValueError, "OSC addresses must begin with '/' and contain no NUL characters.");
        return NULL;
    }

    return path;
}

static PyObject *OscReceiver_addresses(OscReceiver *self, PyObject *arg, int remove)
{
    PyObject *paths;
    if (PyList_Check(arg))
    {
        Py_INCREF(arg);
        paths = arg;
    }
    else
    {
        paths = PyList_New(1);
        if (paths)
        {
            Py_INCREF(arg);
            PyList_SET_ITEM(paths, 0, arg);
        }
    }

    if (!paths)
    {
        return NULL;
    }

    for (Py_ssize_t i = 0; i < PyList_GET_SIZE(paths); i++)
    {
        if (!osc_path(PyList_GET_ITEM(paths, i)))
        {
            Py_DECREF(paths);
            return NULL;
        }
    }

    for (Py_ssize_t i = 0; i < PyList_GET_SIZE(paths); i++)
    {
        const char *path = osc_path(PyList_GET_ITEM(paths, i));
        asig_status status = remove ? asig_osc_receiver_del_address(&self->dsp, path) :
                                     asig_osc_receiver_add_address(&self->dsp, path);
        if (osc_error(status) < 0)
        {
            Py_DECREF(paths);
            return NULL;
        }
    }

    Py_DECREF(paths);
    Py_RETURN_NONE;
}

static PyObject *OscReceiver_addAddress(OscReceiver *self, PyObject *arg)
{
    return OscReceiver_addresses(self, arg, 0);
}

static PyObject *OscReceiver_delAddress(OscReceiver *self, PyObject *arg)
{
    return OscReceiver_addresses(self, arg, 1);
}

static PyObject *OscReceiver_setValue(OscReceiver *self, PyObject *args, PyObject *kwds)
{
    PyObject *address;
    double value;
    /* Explicit value edits share the same native storage as network messages. */
    static char *keywords[] = {"address", "value", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "Od", keywords, &address, &value))
    {
        return NULL;
    }

    const char *path = osc_path(address);
    if (!path || osc_error(asig_osc_receiver_set_value(&self->dsp, path, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *OscReceiver_getServer(OscReceiver *self)
{
    Py_INCREF(self->server);

    return self->server;
}

static PyObject *OscReceiver_getStream(OscReceiver *self)
{
    Py_INCREF(self->stream);

    return (PyObject *)self->stream;
}

static PyObject *OscReceiver_getPort(OscReceiver *self)
{
    return PyLong_FromLong(asig_osc_receiver_get_port(&self->dsp));
}

static PyObject *OscReceiver_play(OscReceiver *self, PyObject *args, PyObject *kwds)
{
    return Asig_PlayStream((PyObject *)self, self->server, &self->dsp.stream,
                          self->dsp.sr, self->dsp.bufsize, args, kwds, 0);
}

static PyObject *OscReceiver_stop(OscReceiver *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.stream, self->dsp.sr, self->dsp.bufsize, args, kwds);
}

static PyObject *OscReceiver_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *address;
    int port;
    /* One receiver serves all audio views on this UDP port. */
    static char *keywords[] = {"port", "address", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "iO!", keywords, &port, &PyList_Type, &address))
    {
        return NULL;
    }

    OscReceiver *self = (OscReceiver *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_status status = asig_osc_receiver_init_from_server(&self->dsp, &((Server *)self->server)->dsp, port, NULL);
    if (osc_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_bindCore(self->stream, &self->dsp.stream);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(OscReceiver_compute_next_data_frame));
    PyObject *result = OscReceiver_addAddress(self, address);
    if (!result)
    {
        Py_DECREF(self);
        return NULL;
    }

    Py_DECREF(result);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    asig_stream_start(&self->dsp.stream, 0, 0, 0, 0);

    return (PyObject *)self;
}

static PyMemberDef OscReceiver_members[] =
{
    {"server", T_OBJECT_EX, offsetof(OscReceiver, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(OscReceiver, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

static PyMethodDef OscReceiver_methods[] =
{
    {"getPort", (PyCFunction)OscReceiver_getPort, METH_NOARGS, "Returns the bound UDP port."},
    {"getServer", (PyCFunction)OscReceiver_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)OscReceiver_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)OscReceiver_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)OscReceiver_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"addAddress", (PyCFunction)OscReceiver_addAddress, METH_O, "Add a new address to the dictionary."},
    {"delAddress", (PyCFunction)OscReceiver_delAddress, METH_O, "Remove an address from the dictionary."},
    {"setValue", (PyCFunction)OscReceiver_setValue, METH_VARARGS | METH_KEYWORDS, "Sets value for a specified address."},
    {NULL}  /* Sentinel */
};

static PyType_Slot OscReceiverType_slots[] =
{
    {Py_tp_dealloc, OscReceiver_dealloc},
    {Py_tp_doc, "OscReceiver objects. Receive values via Open Sound Control protocol."},
    {Py_tp_traverse, OscReceiver_traverse},
    {Py_tp_clear, OscReceiver_clear},
    {Py_tp_methods, OscReceiver_methods},
    {Py_tp_members, OscReceiver_members},
    {Py_tp_new, OscReceiver_new},
    {0, NULL}
};

static PyType_Spec OscReceiverType_spec =
{
    "_pyo.OscReceiver_base",
    sizeof(OscReceiver),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    OscReceiverType_slots
};

PyTypeObject *
PyoCreateOscReceiverType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &OscReceiverType_spec, NULL);
}

/* Python references and concrete native OscReceive state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    asig_osc_receive dsp;
} OscReceive;

static void OscReceive_compute_next_data_frame(OscReceive *self)
{
    asig_osc_receive_process(&self->dsp);
}

static int OscReceive_traverse(OscReceive *self, visitproc visit, void *arg)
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

static int OscReceive_clear(OscReceive *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_osc_receive_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input);
    Py_CLEAR(self->server);
    return 0;
}

static void OscReceive_dealloc(OscReceive *self)
{
    pyo_GC_UNTRACK(self);
    OscReceive_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *OscReceive_getServer(OscReceive *self)
{
    Py_INCREF(self->server);
    return self->server;
}

static PyObject *OscReceive_getStream(OscReceive *self)
{
    Py_INCREF(self->stream);
    return (PyObject *)self->stream;
}

static PyObject *OscReceive_play(OscReceive *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *OscReceive_stop(OscReceive *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Stop(&self->dsp.base, args, kwds);
    return result;
}

static PyObject *OscReceive_setMul(OscReceive *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *OscReceive_setAdd(OscReceive *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *OscReceive_setSub(OscReceive *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *OscReceive_setDiv(OscReceive *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *OscReceive_multiply(OscReceive *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *OscReceive_add(OscReceive *self, PyObject *arg)
{
    ADD
}

static PyObject *OscReceive_sub(OscReceive *self, PyObject *arg)
{
    SUB
}

static PyObject *OscReceive_div(OscReceive *self, PyObject *arg)
{
    DIV
}

static PyObject *OscReceive_inplace_multiply(OscReceive *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *OscReceive_inplace_add(OscReceive *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *OscReceive_inplace_sub(OscReceive *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *OscReceive_inplace_div(OscReceive *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *OscReceive_setInterpolation(OscReceive *self, PyObject *arg)
{
    long mode = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (mode < INT_MIN || mode > INT_MAX)
    {
        PyErr_SetString(PyExc_OverflowError, "Interpolation selector exceeds C int range.");
        return NULL;
    }

    asig_osc_receive_set_interpolation(&self->dsp, (int)mode);
    Py_RETURN_NONE;
}

static PyObject *OscReceive_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *address, *mul = NULL, *add = NULL;
    /* Preserve the producer/path/arithmetic constructor order. */
    static char *keywords[] = {"input", "address", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OO|OO", keywords, &input, &address, &mul, &add))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(input, PyoType_GetCurrent(PYO_RUNTIME_TYPE_OSC_RECEIVER)))
    {
        PyErr_SetString(PyExc_TypeError, "OscReceive input must be an OscReceiver_base.");
        return NULL;
    }

    const char *path = osc_path(address);
    if (!path)
    {
        return NULL;
    }

    OscReceive *self = (OscReceive *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_status status = asig_osc_receive_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        &((OscReceiver *)input)->dsp,
        path,
        NULL
    );
    if (osc_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Py_INCREF(input);
    self->input = input;
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(OscReceive_compute_next_data_frame));
    if (mul)
    {
        PyObject *result = OscReceive_setMul(self, mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = OscReceive_setAdd(self, add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    asig_object_play(&self->dsp.base);

    return (PyObject *)self;
}

static PyObject *OscReceive_get_mul(OscReceive *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int OscReceive_set_mul(OscReceive *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger parameters.");
        return -1;
    }

    PyObject *result = OscReceive_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *OscReceive_get_add(OscReceive *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int OscReceive_set_add(OscReceive *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger parameters.");
        return -1;
    }

    PyObject *result = OscReceive_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

/* Native-backed parameter descriptors. */
static PyGetSetDef OscReceive_getset[] =
{
    {"mul", (getter)OscReceive_get_mul, (setter)OscReceive_set_mul, "mul parameter.", NULL},
    {"add", (getter)OscReceive_get_add, (setter)OscReceive_set_add, "add parameter.", NULL},
    {NULL}
};

/* Python lifetime references exposed for compatibility. */
static PyMemberDef OscReceive_members[] =
{
    {"server", T_OBJECT_EX, offsetof(OscReceive, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(OscReceive, stream), READONLY, "Scheduling stream."},
    {NULL}
};

static PyMethodDef OscReceive_methods[] =
{
    {"getServer", (PyCFunction)OscReceive_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)OscReceive_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)OscReceive_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)OscReceive_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setInterpolation", (PyCFunction)OscReceive_setInterpolation, METH_O, "Sets interpolation on or off."},
    {"setMul", (PyCFunction)OscReceive_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)OscReceive_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)OscReceive_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)OscReceive_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

static PyType_Slot OscReceiveType_slots[] =
{
    {Py_tp_dealloc, OscReceive_dealloc},
    {Py_tp_doc, "OscReceive objects. Receive values via Open Sound Control protocol."},
    {Py_tp_traverse, OscReceive_traverse},
    {Py_tp_clear, OscReceive_clear},
    {Py_tp_methods, OscReceive_methods},
    {Py_tp_members, OscReceive_members},
    {Py_tp_getset, OscReceive_getset},
    {Py_nb_add, OscReceive_add},
    {Py_nb_subtract, OscReceive_sub},
    {Py_nb_multiply, OscReceive_multiply},
    {Py_nb_true_divide, OscReceive_div},
    {Py_nb_inplace_add, OscReceive_inplace_add},
    {Py_nb_inplace_subtract, OscReceive_inplace_sub},
    {Py_nb_inplace_multiply, OscReceive_inplace_multiply},
    {Py_nb_inplace_true_divide, OscReceive_inplace_div},
    {Py_tp_new, OscReceive_new},
    {0, NULL}
};

static PyType_Spec OscReceiveType_spec =
{
    "_pyo.OscReceive_base",
    sizeof(OscReceive),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    OscReceiveType_slots
};

PyTypeObject *
PyoCreateOscReceiveType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &OscReceiveType_spec, NULL);
}

/* Reject embedded NULs before a string is copied into a native network object. */
static const char *osc_text(PyObject *object)
{
    Py_ssize_t length;
    const char *text = PyUnicode_AsUTF8AndSize(object, &length);
    if (text && (Py_ssize_t)strlen(text) != length)
    {
        PyErr_SetString(PyExc_ValueError, "OSC strings must not contain embedded NUL characters.");

        return NULL;
    }

    return text;
}

/* Python owners around the concrete native OscSend processor. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter input;
    asig_osc_send dsp;
} OscSend;

static void OscSend_compute(OscSend *self)
{
    asig_status status = asig_osc_send_process(&self->dsp);
    if (status != ASIG_OK)
    {
        if (!PyErr_Occurred())
        {
            osc_error(status);
        }

        PyErr_Print();
    }
}

static int OscSend_traverse(OscSend *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);

    return 0;
}

static int OscSend_clear(OscSend *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_osc_send_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Py_CLEAR(self->server);

    return 0;
}

static void OscSend_dealloc(OscSend *self)
{
    pyo_GC_UNTRACK(self);
    OscSend_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *OscSend_getServer(OscSend *self)
{
    return Py_NewRef(self->server);
}

static PyObject *OscSend_getStream(OscSend *self)
{
    return Py_NewRef(self->stream);
}

static PyObject *OscSend_play(OscSend *self, PyObject *args, PyObject *kwds)
{
    return Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.stream,
        self->dsp.sr,
        self->dsp.bufsize,
        args,
        kwds,
        0
    );
}

static PyObject *OscSend_stop(OscSend *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.stream, self->dsp.sr, self->dsp.bufsize, args, kwds);
}

static PyObject *OscSend_setInput(OscSend *self, PyObject *arg)
{
    Stream *stream = Asig_GetStream(arg, self->dsp.bufsize);
    if (!stream)
    {
        return NULL;
    }

    if (osc_error(asig_osc_send_set_input(&self->dsp, stream->core)) < 0)
    {
        Py_DECREF(stream);

        return NULL;
    }

    AsigParameter next = {Py_NewRef(arg), stream};
    Asig_ClearParameter(&self->input);
    self->input = next;

    Py_RETURN_NONE;
}

static PyObject *OscSend_get_input(OscSend *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input.object);
}

static int OscSend_set_input(OscSend *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete OSC input.");

        return -1;
    }

    PyObject *result = OscSend_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *OscSend_setBufferRate(OscSend *self, PyObject *arg)
{
    long blocks = PyLong_AsLong(arg);
    if (blocks == -1 && PyErr_Occurred())
    {
        return NULL;
    }

    if (blocks > INT_MAX)
    {
        PyErr_SetString(PyExc_OverflowError, "OSC block interval does not fit an int.");

        return NULL;
    }

    if (osc_error(asig_osc_send_set_buffer_rate(&self->dsp, blocks < 1 ? 1 : (int)blocks)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *OscSend_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *address, *host = NULL;
    int port;
    /* Original input/port/path/optional-host order. */
    static char *keywords[] = {"input", "port", "address", "host", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OiO|O", keywords, &input, &port, &address, &host))
    {
        return NULL;
    }

    const char *path = osc_path(address);
    const char *hostname = host ? osc_text(host) : NULL;
    if (!path || (host && !hostname))
    {
        return NULL;
    }

    OscSend *self = (OscSend *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    self->input.stream = Asig_GetStream(input, asig_server_get_buffer_size(&((Server *)self->server)->dsp));
    if (!self->input.stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input.object = Py_NewRef(input);
    if (osc_error(asig_osc_send_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input.stream->core,
        hostname,
        port,
        path,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_bindCore(self->stream, &self->dsp.stream);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(OscSend_compute));
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Immutable binding identities. */
static PyMemberDef OscSend_members[] = {
    {"server", T_OBJECT_EX, offsetof(OscSend, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(OscSend, stream), READONLY, "Stream."},
    {NULL}
};

/* Checked native-backed attributes. */
static PyGetSetDef OscSend_getset[] = {
    {"input", (getter)OscSend_get_input, (setter)OscSend_set_input, NULL, NULL},
    {NULL}
};

/* Public method inventory. */
static PyMethodDef OscSend_methods[] = {
    {"getServer", (PyCFunction)OscSend_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)OscSend_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)OscSend_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)OscSend_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setBufferRate", (PyCFunction)OscSend_setBufferRate, METH_O, "setBufferRate."},
    {NULL}
};

/* Heap type lifecycle slots. */
static PyType_Slot OscSendType_slots[] = {
    {Py_tp_dealloc, OscSend_dealloc},
    {Py_tp_traverse, OscSend_traverse},
    {Py_tp_clear, OscSend_clear},
    {Py_tp_methods, OscSend_methods},
    {Py_tp_members, OscSend_members},
    {Py_tp_getset, OscSend_getset},
    {Py_tp_new, OscSend_new},
    {Py_tp_doc, "OscSend OSC network processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec OscSendType_spec = {
    "_pyo.OscSend_base", sizeof(OscSend), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, OscSendType_slots
};

PyTypeObject *PyoCreateOscSendType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &OscSendType_spec, NULL);
}

/* Python lifetime references around the native shared UDP receiver. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    asig_osc_list_receiver dsp;
} OscListReceiver;

static void OscListReceiver_compute_next_data_frame(OscListReceiver *self)
{
    asig_status status = asig_osc_list_receiver_process(&self->dsp);
    if (osc_error(status) < 0)
    {
        PyErr_Print();
    }
}

static int OscListReceiver_traverse(OscListReceiver *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);

    return 0;
}

static int OscListReceiver_clear(OscListReceiver *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_osc_list_receiver_destroy(&self->dsp);
    Py_CLEAR(self->server);

    return 0;
}

static void OscListReceiver_dealloc(OscListReceiver *self)
{
    pyo_GC_UNTRACK(self);
    OscListReceiver_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *OscListReceiver_addresses(OscListReceiver *self, PyObject *arg, int remove)
{
    PyObject *paths;
    if (PyList_Check(arg))
    {
        Py_INCREF(arg);
        paths = arg;
    }
    else
    {
        paths = PyList_New(1);
        if (paths)
        {
            Py_INCREF(arg);
            PyList_SET_ITEM(paths, 0, arg);
        }
    }

    if (!paths)
    {
        return NULL;
    }

    for (Py_ssize_t i = 0; i < PyList_GET_SIZE(paths); i++)
    {
        if (!osc_path(PyList_GET_ITEM(paths, i)))
        {
            Py_DECREF(paths);
            return NULL;
        }
    }

    for (Py_ssize_t i = 0; i < PyList_GET_SIZE(paths); i++)
    {
        const char *path = osc_path(PyList_GET_ITEM(paths, i));
        asig_status status = remove ? asig_osc_list_receiver_del_address(&self->dsp, path) :
                                     asig_osc_list_receiver_add_address(&self->dsp, path);
        if (osc_error(status) < 0)
        {
            Py_DECREF(paths);
            return NULL;
        }
    }

    Py_DECREF(paths);
    Py_RETURN_NONE;
}

static PyObject *OscListReceiver_addAddress(OscListReceiver *self, PyObject *arg)
{
    return OscListReceiver_addresses(self, arg, 0);
}

static PyObject *OscListReceiver_delAddress(OscListReceiver *self, PyObject *arg)
{
    return OscListReceiver_addresses(self, arg, 1);
}

static PyObject *OscListReceiver_setValue(OscListReceiver *self, PyObject *args, PyObject *kwds)
{
    PyObject *address, *value;
    /* Complete vectors are validated and converted before native commit. */
    static char *keywords[] = {"address", "value", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OO", keywords, &address, &value))
    {
        return NULL;
    }

    const char *path = osc_path(address);
    PyObject *snapshot = PyList_Check(value) ? PyList_AsTuple(value) : NULL;
    if (!snapshot && !PyErr_Occurred())
    {
        PyErr_SetString(PyExc_TypeError, "OSC vector values must be a list.");
    }

    if (!path || !snapshot)
    {
        Py_XDECREF(snapshot);

        return NULL;
    }

    if (PyTuple_GET_SIZE(snapshot) != self->dsp.num)
    {
        Py_DECREF(snapshot);
        PyErr_SetString(PyExc_ValueError, "OSC vector length must equal num.");

        return NULL;
    }

    double *values = PyMem_Malloc((size_t)self->dsp.num * sizeof(double));
    if (!values)
    {
        Py_DECREF(snapshot);

        return PyErr_NoMemory();
    }

    for (int i = 0; i < self->dsp.num; i++)
    {
        values[i] = PyFloat_AsDouble(PyTuple_GET_ITEM(snapshot, i));
        if (PyErr_Occurred())
        {
            PyMem_Free(values);
            Py_DECREF(snapshot);

            return NULL;
        }
    }

    asig_status status = asig_osc_list_receiver_set_values(&self->dsp, path, values);
    PyMem_Free(values);
    Py_DECREF(snapshot);
    if (osc_error(status) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *OscListReceiver_getServer(OscListReceiver *self)
{
    Py_INCREF(self->server);

    return self->server;
}

static PyObject *OscListReceiver_getStream(OscListReceiver *self)
{
    Py_INCREF(self->stream);

    return (PyObject *)self->stream;
}

static PyObject *OscListReceiver_getPort(OscListReceiver *self)
{
    return PyLong_FromLong(asig_osc_list_receiver_get_port(&self->dsp));
}

static PyObject *OscListReceiver_play(OscListReceiver *self, PyObject *args, PyObject *kwds)
{
    return Asig_PlayStream((PyObject *)self, self->server, &self->dsp.stream,
                          self->dsp.sr, self->dsp.bufsize, args, kwds, 0);
}

static PyObject *OscListReceiver_stop(OscListReceiver *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.stream, self->dsp.sr, self->dsp.bufsize, args, kwds);
}

static PyObject *OscListReceiver_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *address;
    int port, num = 8;
    /* One receiver serves all audio views on this UDP port. */
    static char *keywords[] = {"port", "address", "num", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "iO!|i", keywords, &port, &PyList_Type, &address, &num))
    {
        return NULL;
    }

    OscListReceiver *self = (OscListReceiver *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_status status = asig_osc_list_receiver_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        port,
        num,
        NULL
    );
    if (osc_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_bindCore(self->stream, &self->dsp.stream);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(OscListReceiver_compute_next_data_frame));
    PyObject *result = OscListReceiver_addAddress(self, address);
    if (!result)
    {
        Py_DECREF(self);
        return NULL;
    }

    Py_DECREF(result);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

static PyMemberDef OscListReceiver_members[] =
{
    {"server", T_OBJECT_EX, offsetof(OscListReceiver, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(OscListReceiver, stream), READONLY, "Stream object."},
    {NULL}  /* Sentinel */
};

static PyMethodDef OscListReceiver_methods[] =
{
    {"getPort", (PyCFunction)OscListReceiver_getPort, METH_NOARGS, "Returns the bound UDP port."},
    {"getServer", (PyCFunction)OscListReceiver_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)OscListReceiver_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)OscListReceiver_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)OscListReceiver_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"addAddress", (PyCFunction)OscListReceiver_addAddress, METH_O, "Add a new address to the dictionary."},
    {"delAddress", (PyCFunction)OscListReceiver_delAddress, METH_O, "Remove an address from the dictionary."},
    {"setValue", (PyCFunction)OscListReceiver_setValue, METH_VARARGS | METH_KEYWORDS, "Sets value for a specified address."},
    {NULL}  /* Sentinel */
};

static PyType_Slot OscListReceiverType_slots[] =
{
    {Py_tp_dealloc, OscListReceiver_dealloc},
    {Py_tp_doc, "OscListReceiver objects. Receive values via Open Sound Control protocol."},
    {Py_tp_traverse, OscListReceiver_traverse},
    {Py_tp_clear, OscListReceiver_clear},
    {Py_tp_methods, OscListReceiver_methods},
    {Py_tp_members, OscListReceiver_members},
    {Py_tp_new, OscListReceiver_new},
    {0, NULL}
};

static PyType_Spec OscListReceiverType_spec =
{
    "_pyo.OscListReceiver_base",
    sizeof(OscListReceiver),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    OscListReceiverType_slots
};

PyTypeObject *
PyoCreateOscListReceiverType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &OscListReceiverType_spec, NULL);
}

/* Python references and concrete native OscListReceive state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    asig_osc_list_receive dsp;
} OscListReceive;

static void OscListReceive_compute_next_data_frame(OscListReceive *self)
{
    asig_osc_list_receive_process(&self->dsp);
}

static int OscListReceive_traverse(OscListReceive *self, visitproc visit, void *arg)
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

static int OscListReceive_clear(OscListReceive *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_osc_list_receive_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input);
    Py_CLEAR(self->server);

    return 0;
}

static void OscListReceive_dealloc(OscListReceive *self)
{
    pyo_GC_UNTRACK(self);
    OscListReceive_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *OscListReceive_getServer(OscListReceive *self)
{
    Py_INCREF(self->server);

    return self->server;
}

static PyObject *OscListReceive_getStream(OscListReceive *self)
{
    Py_INCREF(self->stream);

    return (PyObject *)self->stream;
}

static PyObject *OscListReceive_play(OscListReceive *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *OscListReceive_stop(OscListReceive *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Stop(&self->dsp.base, args, kwds);

    return result;
}

static PyObject *OscListReceive_setMul(OscListReceive *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *OscListReceive_setAdd(OscListReceive *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *OscListReceive_setSub(OscListReceive *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *OscListReceive_setDiv(OscListReceive *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *OscListReceive_multiply(OscListReceive *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *OscListReceive_add(OscListReceive *self, PyObject *arg)
{
    ADD
}

static PyObject *OscListReceive_sub(OscListReceive *self, PyObject *arg)
{
    SUB
}

static PyObject *OscListReceive_div(OscListReceive *self, PyObject *arg)
{
    DIV
}

static PyObject *OscListReceive_inplace_multiply(OscListReceive *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *OscListReceive_inplace_add(OscListReceive *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *OscListReceive_inplace_sub(OscListReceive *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *OscListReceive_inplace_div(OscListReceive *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *OscListReceive_setInterpolation(OscListReceive *self, PyObject *arg)
{
    long mode = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (mode < INT_MIN || mode > INT_MAX)
    {
        PyErr_SetString(PyExc_OverflowError, "Interpolation selector exceeds C int range.");
        return NULL;
    }

    asig_osc_list_receive_set_interpolation(&self->dsp, (int)mode);
    Py_RETURN_NONE;
}

static PyObject *OscListReceive_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *address, *mul = NULL, *add = NULL;
    int order;
    /* Preserve the producer/path/arithmetic constructor order. */
    static char *keywords[] = {"input", "address", "order", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OOi|OO", keywords, &input, &address, &order, &mul, &add))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(input, PyoType_GetCurrent(PYO_RUNTIME_TYPE_OSC_LIST_RECEIVER)))
    {
        PyErr_SetString(PyExc_TypeError, "OscListReceive input must be an OscListReceiver_base.");
        return NULL;
    }

    const char *path = osc_path(address);
    if (!path)
    {
        return NULL;
    }

    OscListReceive *self = (OscListReceive *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_status status = asig_osc_list_receive_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        &((OscListReceiver *)input)->dsp,
        path,
        order,
        NULL
    );
    if (osc_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Py_INCREF(input);
    self->input = input;
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(OscListReceive_compute_next_data_frame));
    if (mul)
    {
        PyObject *result = OscListReceive_setMul(self, mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = OscListReceive_setAdd(self, add);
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

static PyObject *OscListReceive_get_mul(OscListReceive *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int OscListReceive_set_mul(OscListReceive *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger parameters.");
        return -1;
    }

    PyObject *result = OscListReceive_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *OscListReceive_get_add(OscListReceive *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int OscListReceive_set_add(OscListReceive *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete trigger parameters.");
        return -1;
    }

    PyObject *result = OscListReceive_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed parameter descriptors. */
static PyGetSetDef OscListReceive_getset[] =
{
    {"mul", (getter)OscListReceive_get_mul, (setter)OscListReceive_set_mul, "mul parameter.", NULL},
    {"add", (getter)OscListReceive_get_add, (setter)OscListReceive_set_add, "add parameter.", NULL},
    {NULL}
};

/* Python lifetime references exposed for compatibility. */
static PyMemberDef OscListReceive_members[] =
{
    {"server", T_OBJECT_EX, offsetof(OscListReceive, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(OscListReceive, stream), READONLY, "Scheduling stream."},
    {NULL}
};

static PyMethodDef OscListReceive_methods[] =
{
    {"getServer", (PyCFunction)OscListReceive_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)OscListReceive_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)OscListReceive_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)OscListReceive_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setInterpolation", (PyCFunction)OscListReceive_setInterpolation, METH_O, "Sets interpolation on or off."},
    {"setMul", (PyCFunction)OscListReceive_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)OscListReceive_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)OscListReceive_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)OscListReceive_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

static PyType_Slot OscListReceiveType_slots[] =
{
    {Py_tp_dealloc, OscListReceive_dealloc},
    {Py_tp_doc, "OscListReceive objects. Receive values via Open Sound Control protocol."},
    {Py_tp_traverse, OscListReceive_traverse},
    {Py_tp_clear, OscListReceive_clear},
    {Py_tp_methods, OscListReceive_methods},
    {Py_tp_members, OscListReceive_members},
    {Py_tp_getset, OscListReceive_getset},
    {Py_nb_add, OscListReceive_add},
    {Py_nb_subtract, OscListReceive_sub},
    {Py_nb_multiply, OscListReceive_multiply},
    {Py_nb_true_divide, OscListReceive_div},
    {Py_nb_inplace_add, OscListReceive_inplace_add},
    {Py_nb_inplace_subtract, OscListReceive_inplace_sub},
    {Py_nb_inplace_multiply, OscListReceive_inplace_multiply},
    {Py_nb_inplace_true_divide, OscListReceive_inplace_div},
    {Py_tp_new, OscListReceive_new},
    {0, NULL}
};

static PyType_Spec OscListReceiveType_spec =
{
    "_pyo.OscListReceive_base",
    sizeof(OscListReceive),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    OscListReceiveType_slots
};

PyTypeObject *
PyoCreateOscListReceiveType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &OscListReceiveType_spec, NULL);
}

/* Validate queue shape and builtin payloads without invoking deferred numeric conversion protocols. */
static int osc_validate_payload(const char *types, PyObject *payload)
{
    if (!PyList_Check(payload))
    {
        PyErr_SetString(PyExc_TypeError, "OSC send values must be a list.");

        return -1;
    }

    size_t count = strlen(types);
    PyObject *snapshot = PyList_AsTuple(payload);
    if (!snapshot)
    {
        return -1;
    }

    if ((size_t)PyTuple_GET_SIZE(snapshot) != count)
    {
        Py_DECREF(snapshot);
        PyErr_SetString(PyExc_ValueError, "OSC value count must match the type signature, including flag placeholders.");

        return -1;
    }

    for (size_t i = 0; i < count; i++)
    {
        PyObject *value = PyTuple_GET_ITEM(snapshot, (Py_ssize_t)i);
        char tag = types[i];
        int invalid = 0;
        if (tag == 'i' || tag == 'h')
        {
            invalid = !PyIndex_Check(value);
            if (!invalid && PyLong_Check(value))
            {
                long long integer = PyLong_AsLongLong(value);
                if (PyErr_Occurred())
                {
                    Py_DECREF(snapshot);

                    return -1;
                }

                if (tag == 'i' && (integer < INT32_MIN || integer > INT32_MAX))
                {
                    Py_DECREF(snapshot);
                    PyErr_SetString(PyExc_OverflowError, "OSC i values must fit a signed 32-bit integer.");

                    return -1;
                }
            }
        }
        else if (tag == 'f' || tag == 'd')
        {
            invalid = !PyNumber_Check(value);
        }
        else if (tag == 's')
        {
            invalid = !PyUnicode_Check(value);
            if (!invalid && !osc_text(value))
            {
                Py_DECREF(snapshot);

                return -1;
            }
        }
        else if (tag == 'c')
        {
            invalid = !PyUnicode_Check(value) || PyUnicode_GET_LENGTH(value) != 1;
            if (!invalid)
            {
                invalid = PyUnicode_ReadChar(value, 0) > 127;
            }
        }
        else if (tag == 'b')
        {
            invalid = !(PyBytes_Check(value) || PyByteArray_Check(value) || PyList_Check(value));
            if (!invalid && (PyBytes_Check(value) ? PyBytes_GET_SIZE(value) :
                PyByteArray_Check(value) ? PyByteArray_GET_SIZE(value) : PyList_GET_SIZE(value)) > INT32_MAX)
            {
                invalid = 1;
            }

            if (!invalid && PyList_Check(value))
            {
                for (Py_ssize_t j = 0; j < PyList_GET_SIZE(value); j++)
                {
                    PyObject *item = PyList_GET_ITEM(value, j);
                    if (!PyUnicode_Check(item) || PyUnicode_GET_LENGTH(item) != 1 ||
                        PyUnicode_ReadChar(item, 0) > 255)
                    {
                        invalid = 1;
                        break;
                    }
                }
            }
        }
        else if (tag == 'm')
        {
            PyObject *midi = PySequence_Tuple(value);
            if (!midi)
            {
                Py_DECREF(snapshot);

                return -1;
            }

            invalid = PyTuple_GET_SIZE(midi) != 4;
            for (Py_ssize_t j = 0; !invalid && j < 4; j++)
            {
                long byte = PyLong_AsLong(PyTuple_GET_ITEM(midi, j));
                if (PyErr_Occurred() || byte < 0 || byte > 255)
                {
                    invalid = 1;
                }
            }

            Py_DECREF(midi);
        }

        if (invalid)
        {
            Py_DECREF(snapshot);
            if (!PyErr_Occurred())
            {
                PyErr_SetString(PyExc_ValueError, "OSC payload does not match its declared type.");
            }

            return -1;
        }
    }

    Py_DECREF(snapshot);

    return 0;
}

/* Copy a Python blob into immutable bytes before later numeric conversions can mutate its owner. */
static PyObject *osc_blob_bytes(PyObject *value)
{
    if (PyBytes_Check(value))
    {
        return Py_NewRef(value);
    }

    if (PyByteArray_Check(value))
    {
        return PyBytes_FromStringAndSize(PyByteArray_AS_STRING(value), PyByteArray_GET_SIZE(value));
    }

    PyObject *snapshot = PyList_AsTuple(value);
    if (!snapshot)
    {
        return NULL;
    }

    Py_ssize_t count = PyTuple_GET_SIZE(snapshot);
    PyObject *bytes = PyBytes_FromStringAndSize(NULL, count);
    if (bytes)
    {
        for (Py_ssize_t i = 0; i < count; i++)
        {
            PyObject *character = PyTuple_GET_ITEM(snapshot, i);
            if (!PyUnicode_Check(character) || PyUnicode_GET_LENGTH(character) != 1)
            {
                Py_CLEAR(bytes);
                PyErr_SetString(PyExc_ValueError, "OSC blob lists require single Latin-1 characters.");
                break;
            }

            Py_UCS4 code = PyUnicode_ReadChar(character, 0);
            if (code > 255)
            {
                Py_CLEAR(bytes);
                PyErr_SetString(PyExc_ValueError, "OSC blob characters must fit one byte.");
                break;
            }

            PyBytes_AS_STRING(bytes)[i] = (char)code;
        }
    }

    Py_DECREF(snapshot);

    return bytes;
}

/* Prepare current list contents at dispatch time; all temporaries survive until native copying completes. */
static asig_status osc_prepare_message(void *object, asig_osc_message *message)
{
    PyObject *record = object;
    PyObject *payload = PyTuple_GET_ITEM(record, 1);
    const char *types = osc_text(PyTuple_GET_ITEM(record, 0));
    if (!types || osc_validate_payload(types, payload) < 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    PyObject *snapshot = PyList_AsTuple(payload);
    if (!snapshot)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    size_t count = strlen(types);
    if ((size_t)PyTuple_GET_SIZE(snapshot) != count)
    {
        Py_DECREF(snapshot);
        PyErr_SetString(PyExc_ValueError, "OSC payload length changed during preparation.");

        return ASIG_INVALID_ARGUMENT;
    }

    asig_osc_value *values = count ? PyMem_Calloc(count, sizeof(*values)) : NULL;
    PyObject *owners = PyList_New(0);
    if ((count && !values) || !owners)
    {
        PyMem_Free(values);
        Py_XDECREF(owners);
        Py_DECREF(snapshot);
        PyErr_NoMemory();

        return ASIG_OUT_OF_MEMORY;
    }

    asig_status status = ASIG_INVALID_ARGUMENT;
    for (size_t i = 0; i < count; i++)
    {
        PyObject *value = PyTuple_GET_ITEM(snapshot, (Py_ssize_t)i);
        values[i].type = (asig_osc_type)types[i];
        switch (types[i])
        {
            case 'i':
            case 'h':
            {
                PyObject *index = PyNumber_Index(value);
                if (!index)
                {
                    goto cleanup;
                }

                long long integer = PyLong_AsLongLong(index);
                Py_DECREF(index);
                if (PyErr_Occurred())
                {
                    goto cleanup;
                }

                if (types[i] == 'i')
                {
                    if (integer < INT32_MIN || integer > INT32_MAX)
                    {
                        PyErr_SetString(PyExc_OverflowError, "OSC i values must fit int32.");
                        goto cleanup;
                    }

                    values[i].value.int32_value = (int32_t)integer;
                }
                else
                {
                    values[i].value.int64_value = (int64_t)integer;
                }

                break;
            }

            case 'f':
                values[i].value.float_value = (float)PyFloat_AsDouble(value);
                break;
            case 'd':
                values[i].value.double_value = PyFloat_AsDouble(value);
                break;
            case 's':
                values[i].value.string_value = osc_text(value);
                break;
            case 'c':
                values[i].value.character = PyUnicode_ReadChar(value, 0);
                break;
            case 'b':
            {
                PyObject *bytes = osc_blob_bytes(value);
                if (!bytes)
                {
                    goto cleanup;
                }

                values[i].value.blob.size = (size_t)PyBytes_GET_SIZE(bytes);
                values[i].value.blob.data = PyBytes_AS_STRING(bytes);
                int added = PyList_Append(owners, bytes);
                Py_DECREF(bytes);
                if (added < 0)
                {
                    goto cleanup;
                }

                break;
            }

            case 'm':
            {
                PyObject *midi = PySequence_Tuple(value);
                if (!midi)
                {
                    goto cleanup;
                }

                if (PyTuple_GET_SIZE(midi) != 4)
                {
                    Py_DECREF(midi);
                    PyErr_SetString(PyExc_ValueError, "OSC MIDI requires four bytes.");
                    goto cleanup;
                }

                for (int j = 0; j < 4; j++)
                {
                    long byte = PyLong_AsLong(PyTuple_GET_ITEM(midi, j));
                    if (PyErr_Occurred() || byte < 0 || byte > 255)
                    {
                        Py_DECREF(midi);
                        if (!PyErr_Occurred())
                        {
                            PyErr_SetString(PyExc_ValueError, "OSC MIDI byte exceeds 0..255.");
                        }

                        goto cleanup;
                    }

                    values[i].value.midi[j] = (uint8_t)byte;
                }

                Py_DECREF(midi);
                break;
            }

            case 'T':
            case 'F':
            case 'N':
                break;
        }

        if (PyErr_Occurred())
        {
            goto cleanup;
        }
    }

    status = asig_osc_message_set(message, values, count);

cleanup:
    PyMem_Free(values);
    Py_DECREF(owners);
    Py_DECREF(snapshot);

    return status;
}

static void osc_retain_owner(void *object)
{
    Py_INCREF((PyObject *)object);
}

static void osc_release_owner(void *object)
{
    Py_DECREF((PyObject *)object);
}

/* Python owners around the concrete native OscDataSend processor. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    asig_osc_data_send dsp;
} OscDataSend;

static void OscDataSend_compute(OscDataSend *self)
{
    asig_status status = asig_osc_data_send_process(&self->dsp);
    if (status != ASIG_OK)
    {
        if (!PyErr_Occurred())
        {
            osc_error(status);
        }

        PyErr_Print();
    }
}

static int OscDataSend_traverse(OscDataSend *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    for (size_t i = 0; i < self->dsp.pending_count; i++)
    {
        Py_VISIT((PyObject *)asig_osc_data_send_pending_object(&self->dsp, i));
    }

    return 0;
}

static int OscDataSend_clear(OscDataSend *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_osc_data_send_destroy(&self->dsp);
    Py_CLEAR(self->server);

    return 0;
}

static void OscDataSend_dealloc(OscDataSend *self)
{
    pyo_GC_UNTRACK(self);
    OscDataSend_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *OscDataSend_getServer(OscDataSend *self)
{
    return Py_NewRef(self->server);
}

static PyObject *OscDataSend_getStream(OscDataSend *self)
{
    return Py_NewRef(self->stream);
}

static PyObject *OscDataSend_play(OscDataSend *self, PyObject *args, PyObject *kwds)
{
    return Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.stream,
        self->dsp.sr,
        self->dsp.bufsize,
        args,
        kwds,
        0
    );
}

static PyObject *OscDataSend_stop(OscDataSend *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.stream, self->dsp.sr, self->dsp.bufsize, args, kwds);
}

static PyObject *OscDataSend_send(OscDataSend *self, PyObject *arg)
{
    if (osc_validate_payload(self->dsp.types, arg) < 0)
    {
        return NULL;
    }

    PyObject *types = PyUnicode_FromString(self->dsp.types);
    if (!types)
    {
        return NULL;
    }

    PyObject *record = PyTuple_Pack(2, types, arg);
    Py_DECREF(types);
    if (!record)
    {
        return NULL;
    }

    asig_status status = asig_osc_data_send_enqueue_deferred(
        &self->dsp,
        record,
        osc_prepare_message,
        osc_retain_owner,
        osc_release_owner
    );
    Py_DECREF(record);
    if (osc_error(status) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *OscDataSend_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *types, *address, *host = NULL;
    int port;
    /* Original signature/port/path/optional-host order. */
    static char *keywords[] = {"types", "port", "address", "host", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OiO|O", keywords, &types, &port, &address, &host))
    {
        return NULL;
    }

    const char *signature = osc_text(types);
    const char *path = osc_path(address);
    const char *hostname = host ? osc_text(host) : NULL;
    if (!signature || !path || (host && !hostname))
    {
        return NULL;
    }

    OscDataSend *self = (OscDataSend *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (osc_error(asig_osc_data_send_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        signature,
        hostname,
        port,
        path,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_bindCore(self->stream, &self->dsp.stream);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(OscDataSend_compute));
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Immutable binding identities. */
static PyMemberDef OscDataSend_members[] = {
    {"server", T_OBJECT_EX, offsetof(OscDataSend, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(OscDataSend, stream), READONLY, "Stream."},
    {NULL}
};

/* Public method inventory. */
static PyMethodDef OscDataSend_methods[] = {
    {"getServer", (PyCFunction)OscDataSend_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)OscDataSend_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)OscDataSend_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)OscDataSend_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"send", (PyCFunction)OscDataSend_send, METH_O, "send."},
    {NULL}
};

/* Heap type lifecycle slots. */
static PyType_Slot OscDataSendType_slots[] = {
    {Py_tp_dealloc, OscDataSend_dealloc},
    {Py_tp_traverse, OscDataSend_traverse},
    {Py_tp_clear, OscDataSend_clear},
    {Py_tp_methods, OscDataSend_methods},
    {Py_tp_members, OscDataSend_members},
    {Py_tp_new, OscDataSend_new},
    {Py_tp_doc, "OscDataSend OSC network processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec OscDataSendType_spec = {
    "_pyo.OscDataSend_base", sizeof(OscDataSend), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, OscDataSendType_slots
};

PyTypeObject *PyoCreateOscDataSendType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &OscDataSendType_spec, NULL);
}

/* Python owners around the concrete native OscDataReceive processor. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PyObject *address_path;
    PyObject *callable;
    asig_osc_data_receive dsp;
} OscDataReceive;

static void OscDataReceive_compute(OscDataReceive *self)
{
    asig_status status = asig_osc_data_receive_process(&self->dsp);
    if (status != ASIG_OK)
    {
        if (!PyErr_Occurred())
        {
            osc_error(status);
        }

        PyErr_Print();
    }
}

static int OscDataReceive_traverse(OscDataReceive *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->address_path);
    Py_VISIT(self->callable);

    return 0;
}

static int OscDataReceive_clear(OscDataReceive *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_osc_data_receive_destroy(&self->dsp);
    Py_CLEAR(self->address_path);
    Py_CLEAR(self->callable);
    Py_CLEAR(self->server);

    return 0;
}

static void OscDataReceive_dealloc(OscDataReceive *self)
{
    pyo_GC_UNTRACK(self);
    OscDataReceive_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *OscDataReceive_getServer(OscDataReceive *self)
{
    return Py_NewRef(self->server);
}

static PyObject *OscDataReceive_getStream(OscDataReceive *self)
{
    return Py_NewRef(self->stream);
}

static PyObject *OscDataReceive_play(OscDataReceive *self, PyObject *args, PyObject *kwds)
{
    return Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.stream,
        self->dsp.sr,
        self->dsp.bufsize,
        args,
        kwds,
        0
    );
}

static PyObject *OscDataReceive_stop(OscDataReceive *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.stream, self->dsp.sr, self->dsp.bufsize, args, kwds);
}

/* Build an owned Python call tuple before any user callback sees borrowed packet storage. */
static void OscDataReceive_callback(void *object, const char *path, const asig_osc_value *values, size_t count)
{
    OscDataReceive *self = object;
    if (count > (size_t)PY_SSIZE_T_MAX - 1)
    {
        PyErr_NoMemory();
        PyErr_Print();

        return;
    }

    PyObject *args = PyTuple_New((Py_ssize_t)count + 1);
    if (!args)
    {
        PyErr_Print();

        return;
    }

    PyObject *path_object = PyUnicode_FromString(path);
    if (!path_object)
    {
        Py_DECREF(args);
        PyErr_Print();

        return;
    }

    PyTuple_SET_ITEM(args, 0, path_object);
    for (size_t i = 0; i < count; i++)
    {
        const asig_osc_value *value = &values[i];
        PyObject *item = NULL;
        switch (value->type)
        {
            case ASIG_OSC_INT32:
                item = PyLong_FromLong(value->value.int32_value);
                break;
            case ASIG_OSC_INT64:
                item = PyLong_FromLongLong(value->value.int64_value);
                break;
            case ASIG_OSC_FLOAT:
                item = PyFloat_FromDouble(value->value.float_value);
                break;
            case ASIG_OSC_DOUBLE:
                item = PyFloat_FromDouble(value->value.double_value);
                break;
            case ASIG_OSC_STRING:
                item = PyUnicode_FromString(value->value.string_value);
                break;
            case ASIG_OSC_CHAR:
                item = PyUnicode_FromOrdinal((int)value->value.character);
                break;
            case ASIG_OSC_BLOB:
            {
                if (value->value.blob.size > PY_SSIZE_T_MAX)
                {
                    PyErr_NoMemory();
                    break;
                }

                Py_ssize_t bytes = (Py_ssize_t)value->value.blob.size;
                item = PyList_New(bytes);
                if (item)
                {
                    const unsigned char *data = value->value.blob.data;
                    for (Py_ssize_t j = 0; j < bytes; j++)
                    {
                        PyObject *character = PyUnicode_FromOrdinal(data[j]);
                        if (!character)
                        {
                            Py_CLEAR(item);
                            break;
                        }

                        PyList_SET_ITEM(item, j, character);
                    }
                }

                break;
            }

            case ASIG_OSC_MIDI:
                item = PyList_New(4);
                if (item)
                {
                    for (int j = 0; j < 4; j++)
                    {
                        PyObject *byte = PyLong_FromLong(value->value.midi[j]);
                        if (!byte)
                        {
                            Py_CLEAR(item);
                            break;
                        }

                        PyList_SET_ITEM(item, j, byte);
                    }
                }

                break;
            case ASIG_OSC_TRUE:
                item = Py_NewRef(Py_True);
                break;
            case ASIG_OSC_FALSE:
                item = Py_NewRef(Py_False);
                break;
            case ASIG_OSC_NIL:
                item = Py_NewRef(Py_None);
                break;
        }

        if (!item)
        {
            Py_DECREF(args);
            PyErr_Print();

            return;
        }

        PyTuple_SET_ITEM(args, (Py_ssize_t)i + 1, item);
    }

    PyObject *callable = Py_NewRef(self->callable);
    PyObject *result = PyObject_Call(callable, args, NULL);
    Py_DECREF(callable);
    Py_DECREF(args);
    if (!result)
    {
        PyErr_Print();
    }

    Py_XDECREF(result);
}

/* Refresh patterns before every incoming message to preserve direct edits to the shared Python list. */
static asig_status OscDataReceive_prepare(void *object)
{
    OscDataReceive *self = object;
    PyObject *snapshot = PyList_AsTuple(self->address_path);
    if (!snapshot)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    Py_ssize_t count = PyTuple_GET_SIZE(snapshot);
    const char **paths = count ? PyMem_Malloc((size_t)count * sizeof(*paths)) : NULL;
    if (count && !paths)
    {
        Py_DECREF(snapshot);
        PyErr_NoMemory();

        return ASIG_OUT_OF_MEMORY;
    }

    asig_status status = ASIG_INVALID_ARGUMENT;
    for (Py_ssize_t i = 0; i < count; i++)
    {
        PyObject *path = PyTuple_GET_ITEM(snapshot, i);
        if (PyBytes_Check(path))
        {
            Py_ssize_t length = PyBytes_GET_SIZE(path);
            paths[i] = PyBytes_AS_STRING(path);
            if (!length || paths[i][0] != '/' || (Py_ssize_t)strlen(paths[i]) != length)
            {
                PyErr_SetString(PyExc_ValueError, "OSC patterns must begin with / and contain no NUL.");
                goto cleanup;
            }
        }
        else
        {
            paths[i] = osc_path(path);
            if (!paths[i])
            {
                goto cleanup;
            }
        }
    }

    status = asig_osc_data_receive_set_patterns(&self->dsp, paths, (size_t)count);

cleanup:
    PyMem_Free(paths);
    Py_DECREF(snapshot);

    return status;
}

static PyObject *OscDataReceive_addAddress(OscDataReceive *self, PyObject *arg)
{
    PyObject *snapshot = PyList_GetSlice(self->address_path, 0, PyList_GET_SIZE(self->address_path));
    if (!snapshot)
    {
        return NULL;
    }

    PyObject *additions = PyList_Check(arg) ? PyList_AsTuple(arg) : PyTuple_Pack(1, arg);
    if (!additions)
    {
        Py_DECREF(snapshot);

        return NULL;
    }

    for (Py_ssize_t i = 0; i < PyTuple_GET_SIZE(additions); i++)
    {
        if (PyList_Append(self->address_path, PyTuple_GET_ITEM(additions, i)) < 0)
        {
            Py_DECREF(additions);
            Py_DECREF(snapshot);

            return NULL;
        }
    }

    Py_DECREF(additions);
    asig_status status = OscDataReceive_prepare(self);
    if (status != ASIG_OK)
    {
        PyList_SetSlice(self->address_path, 0, PyList_GET_SIZE(self->address_path), snapshot);
    }

    Py_DECREF(snapshot);
    if (PyErr_Occurred() || osc_error(status) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *OscDataReceive_delAddress(OscDataReceive *self, PyObject *arg)
{
    Py_ssize_t index = PyLong_AsSsize_t(arg);
    if (index == -1 && PyErr_Occurred())
    {
        return NULL;
    }

    PyObject *snapshot = PyList_GetSlice(self->address_path, 0, PyList_GET_SIZE(self->address_path));
    if (!snapshot)
    {
        return NULL;
    }

    if (PySequence_DelItem(self->address_path, index) < 0)
    {
        Py_DECREF(snapshot);

        return NULL;
    }

    asig_status status = OscDataReceive_prepare(self);
    if (status != ASIG_OK)
    {
        PyList_SetSlice(self->address_path, 0, PyList_GET_SIZE(self->address_path), snapshot);
    }

    Py_DECREF(snapshot);
    if (PyErr_Occurred() || osc_error(status) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *OscDataReceive_getPort(OscDataReceive *self)
{
    return PyLong_FromLong(asig_osc_data_receive_get_port(&self->dsp));
}

static PyObject *OscDataReceive_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *address, *callable;
    int port;
    /* Original port/address-list/callback constructor order. */
    static char *keywords[] = {"port", "address", "callable", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "iO!O", keywords, &port, &PyList_Type, &address, &callable))
    {
        return NULL;
    }

    if (!PyCallable_Check(callable))
    {
        PyErr_SetString(PyExc_TypeError, "OSC receiver callback must be callable.");

        return NULL;
    }

    OscDataReceive *self = (OscDataReceive *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    self->address_path = Py_NewRef(address);
    self->callable = Py_NewRef(callable);
    if (osc_error(asig_osc_data_receive_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        port,
        NULL,
        0,
        OscDataReceive_callback,
        OscDataReceive_prepare,
        self,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = OscDataReceive_prepare(self);
    if (PyErr_Occurred() || osc_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_bindCore(self->stream, &self->dsp.stream);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(OscDataReceive_compute));
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Immutable binding identities. */
static PyMemberDef OscDataReceive_members[] = {
    {"server", T_OBJECT_EX, offsetof(OscDataReceive, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(OscDataReceive, stream), READONLY, "Stream."},
    {NULL}
};

/* Public method inventory. */
static PyMethodDef OscDataReceive_methods[] = {
    {"getServer", (PyCFunction)OscDataReceive_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)OscDataReceive_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)OscDataReceive_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)OscDataReceive_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"addAddress", (PyCFunction)OscDataReceive_addAddress, METH_O, "addAddress."},
    {"delAddress", (PyCFunction)OscDataReceive_delAddress, METH_O, "delAddress."},
    {"getPort", (PyCFunction)OscDataReceive_getPort, METH_NOARGS, "getPort."},
    {NULL}
};

/* Heap type lifecycle slots. */
static PyType_Slot OscDataReceiveType_slots[] = {
    {Py_tp_dealloc, OscDataReceive_dealloc},
    {Py_tp_traverse, OscDataReceive_traverse},
    {Py_tp_clear, OscDataReceive_clear},
    {Py_tp_methods, OscDataReceive_methods},
    {Py_tp_members, OscDataReceive_members},
    {Py_tp_new, OscDataReceive_new},
    {Py_tp_doc, "OscDataReceive OSC network processor."},
    {0, NULL}
};

/* Heap type identity. */
static PyType_Spec OscDataReceiveType_spec = {
    "_pyo.OscDataReceive_base", sizeof(OscDataReceive), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, OscDataReceiveType_slots
};

PyTypeObject *PyoCreateOscDataReceiveType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &OscDataReceiveType_spec, NULL);
}
