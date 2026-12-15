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
#include <limits.h>
#include <math.h>
#include "structmember.h"
#include <math.h>
#include <limits.h>
#include <math.h>
#include "pyomodule.h"
#include "streammodule.h"
#include "servermodule.h"
#include "dummymodule.h"
#include "soundfile.h"
#include "matrixmodule.h"

#include "asigmodule.h"

static int spectral_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid spectral size, hop, selector, or stream connection.");
    }

    return -1;
}

static int spectral_input(AsigParameter *reference, PyObject *object, int frames)
{
    reference->stream = Asig_GetStream(object, frames);
    if (!reference->stream)
    {
        return -1;
    }

    Py_INCREF(object);
    reference->object = object;
    return 0;
}

/* Access converter producers defined after the inverse-transform section. */
static asig_multi_output *CarToPolMain_get_base(PyObject *object);
static asig_multi_output *PolToCarMain_get_base(PyObject *object);
static asig_multi_output *FrameDeltaMain_get_base(PyObject *object);
static asig_multi_output *FrameAccumMain_get_base(PyObject *object);
static asig_multi_output *VectralMain_get_base(PyObject *object);


/* Python-owned connections and native state for FFTMain. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter input;
    asig_fft dsp;
} FFTMain;

static void FFTMain_compute(FFTMain *self)
{
    asig_fft_process(&self->dsp);
}

static int FFTMain_traverse(FFTMain *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    return 0;
}

static int FFTMain_clear(FFTMain *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_fft_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Py_CLEAR(self->server);
    return 0;
}

static void FFTMain_dealloc(FFTMain *self)
{
    pyo_GC_UNTRACK(self);
    FFTMain_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *FFTMain_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    int size = 1024, hopsize = 0, wintype = 2;

    static char *keywords[] = {"input", "size", "hopsize", "wintype", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|iii", keywords, &input, &size, &hopsize, &wintype))
    {
        return NULL;
    }

    FFTMain *self = (FFTMain *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP

    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (spectral_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_status status = asig_fft_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        size,
        hopsize,
        (asig_window_type)wintype,
        NULL
    );

    if (spectral_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(FFTMain_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);

    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

static PyObject *FFTMain_play(FFTMain *self, PyObject *args, PyObject *kwds)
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

static PyObject *FFTMain_stop(FFTMain *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *FFTMain_getServer(FFTMain *self)
{
    GET_SERVER
}

static PyObject *FFTMain_getStream(FFTMain *self)
{
    GET_STREAM
}

static int FFTMain_set_input(FFTMain *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Expected a spectral input stream.");
        return -1;
    }

    AsigParameter next = {NULL, NULL};
    if (spectral_input(&next, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    asig_status status = asig_fft_set_inputs(&self->dsp, next.stream->core);
    if (spectral_error(status) < 0)
    {
        Asig_ClearParameter(&next);
        return -1;
    }

    AsigParameter *reference = &self->input;
    AsigParameter previous = *reference;
    *reference = next;
    Asig_ClearParameter(&previous);
    return 0;
}

static PyObject *FFTMain_get_input(FFTMain *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->input, 0);
}

/* Native connections with retained Python source owners. */
static PyGetSetDef FFTMain_getset[] = {
    {"input", (getter)FFTMain_get_input, (setter)FFTMain_set_input, NULL, NULL},
    {NULL}
};

/* Immutable server and scheduling stream identities for FFTMain. */
static PyMemberDef FFTMain_members[] = {
    {"server", T_OBJECT_EX, offsetof(FFTMain, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(FFTMain, stream), READONLY, "Scheduling stream."},
    {NULL}
};

static PyObject *FFTMain_setSize(FFTMain *self, PyObject *args, PyObject *kwds)
{
    int size, hopsize;
    static char *keywords[] = {"size", "hopsize", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "ii", keywords, &size, &hopsize) ||
        spectral_error(asig_fft_set_size(&self->dsp, size, hopsize)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *FFTMain_setWinType(FFTMain *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (value < INT_MIN || value > INT_MAX)
    {
        PyErr_SetString(PyExc_OverflowError, "Window selector exceeds C int range.");
        return NULL;
    }

    asig_fft_set_window(&self->dsp, (asig_window_type)value);
    Py_RETURN_NONE;
}

/* Methods of the FFTMain processing-only producer. */
static PyMethodDef FFTMain_methods[] = {
    {"getServer", (PyCFunction)FFTMain_getServer, METH_NOARGS, "Return server."},
    {"_getStream", (PyCFunction)FFTMain_getStream, METH_NOARGS, "Return scheduling stream."},
    {"play", (PyCFunction)FFTMain_play, METH_VARARGS | METH_KEYWORDS, "Start processing."},
    {"stop", (PyCFunction)FFTMain_stop, METH_VARARGS | METH_KEYWORDS, "Stop processing."},
    {"setSize", (PyCFunction)FFTMain_setSize, METH_VARARGS | METH_KEYWORDS, "Replace transform size and offset."},
    {"setWinType", (PyCFunction)FFTMain_setWinType, METH_O, "Replace window."},
    {NULL}
};

/* Python type metadata for FFTMain. */
static PyType_Slot FFTMainType_slots[] = {
    {Py_tp_dealloc, FFTMain_dealloc},
    {Py_tp_traverse, FFTMain_traverse},
    {Py_tp_clear, FFTMain_clear},
    {Py_tp_methods, FFTMain_methods},
    {Py_tp_members, FFTMain_members},
    {Py_tp_getset, FFTMain_getset},
    {Py_tp_new, FFTMain_new},
    {0, NULL}
};

/* Heap type specification for FFTMain. */
static PyType_Spec FFTMainType_spec = {
    "_pyo.FFTMain_base",
    sizeof(FFTMain),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    FFTMainType_slots
};

PyTypeObject *PyoCreateFFTMainType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &FFTMainType_spec, NULL);
}

/* Python-owned selected component; arithmetic and scheduling belong to its native view. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_output dsp;
} SpectralOutput;

static void SpectralOutput_compute(SpectralOutput *self)
{
    asig_output_process(&self->dsp);
}

static int SpectralOutput_traverse(SpectralOutput *self, visitproc visit, void *arg)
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

static int SpectralOutput_clear(SpectralOutput *self)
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

static void SpectralOutput_dealloc(SpectralOutput *self)
{
    pyo_GC_UNTRACK(self);
    SpectralOutput_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *SpectralOutput_getServer(SpectralOutput *self)
{
    GET_SERVER
}

static PyObject *SpectralOutput_getStream(SpectralOutput *self)
{
    GET_STREAM
}

static PyObject *SpectralOutput_play(SpectralOutput *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *SpectralOutput_stop(SpectralOutput *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *SpectralOutput_setMul(SpectralOutput *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *SpectralOutput_setAdd(SpectralOutput *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SpectralOutput_setDiv(SpectralOutput *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *SpectralOutput_setSub(SpectralOutput *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SpectralOutput_multiply(SpectralOutput *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *SpectralOutput_add(SpectralOutput *self, PyObject *arg)
{
    ADD
}

static PyObject *SpectralOutput_sub(SpectralOutput *self, PyObject *arg)
{
    SUB
}

static PyObject *SpectralOutput_div(SpectralOutput *self, PyObject *arg)
{
    DIV
}

static PyObject *SpectralOutput_inplace_multiply(SpectralOutput *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *SpectralOutput_inplace_add(SpectralOutput *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *SpectralOutput_inplace_sub(SpectralOutput *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *SpectralOutput_inplace_div(SpectralOutput *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *SpectralOutput_get_mul(SpectralOutput *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int SpectralOutput_set_mul(SpectralOutput *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = SpectralOutput_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *SpectralOutput_get_add(SpectralOutput *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int SpectralOutput_set_add(SpectralOutput *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = SpectralOutput_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *SpectralOutput_get_input(SpectralOutput *self, void *closure)
{
    return PyObject_GetAttrString(self->producer, closure ? "input2" : "input");
}

static int SpectralOutput_set_input(SpectralOutput *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete spectral inputs.");
        return -1;
    }

    return PyObject_SetAttrString(self->producer, closure ? "input2" : "input", value);
}

/* Native arithmetic properties with retained Python source lifetimes. */
static PyGetSetDef SpectralOutput_getset[] = {
    {"input", (getter)SpectralOutput_get_input, (setter)SpectralOutput_set_input, NULL, NULL},
    {"input2", (getter)SpectralOutput_get_input, (setter)SpectralOutput_set_input, NULL, (void *)1},
    {"mul", (getter)SpectralOutput_get_mul, (setter)SpectralOutput_set_mul, NULL, NULL},
    {"add", (getter)SpectralOutput_get_add, (setter)SpectralOutput_set_add, NULL, NULL},
    {NULL}
};

/* Immutable registry and stream ownership for audio bindings. */
static PyMemberDef SpectralOutput_members[] = {
    {"server", T_OBJECT_EX, offsetof(SpectralOutput, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(SpectralOutput, stream), READONLY, "Audio stream."},
    {NULL}
};

static PyObject *SpectralOutput_new_kind(PyTypeObject *type, PyObject *args, PyObject *kwds, int kind)
{
    PyObject *input, *input2 = NULL, *producer = NULL, *mul = NULL, *add = NULL;
    int channel;
    int private_producer;
    static char *fft_keywords[] = {"mainSplitter", "chnl", "mul", "add", NULL};
    static char *pair_keywords[] = {"input", "input2", "chnl", "mul", "add", "producer", NULL};
    if (kind == 0 || kind >= 3)
    {
        if (!PyArg_ParseTupleAndKeywords(args, kwds, "Oi|OO", fft_keywords, &producer, &channel, &mul, &add))
        {
            return NULL;
        }
    }
    else if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OOi|OOO",
        pair_keywords,
        &input,
        &input2,
        &channel,
        &mul,
        &add,
        &producer
    ))
    {
        return NULL;
    }

    PyTypeObject *producer_type = PyoType_GetCurrent(kind == 0 ? PYO_RUNTIME_TYPE_FFTMAIN :
        kind == 1 ? PYO_RUNTIME_TYPE_CARTOPOLMAIN : kind == 2 ? PYO_RUNTIME_TYPE_POLTOCARMAIN :
        kind == 3 ? PYO_RUNTIME_TYPE_FRAMEDELTAMAIN : kind == 4 ? PYO_RUNTIME_TYPE_FRAMEACCUMMAIN :
        PYO_RUNTIME_TYPE_VECTRALMAIN);
    private_producer = producer == NULL;
    if (producer)
    {
        if (!PyObject_TypeCheck(producer, producer_type))
        {
            PyErr_SetString(PyExc_TypeError, "Expected a matching spectral producer.");
            return NULL;
        }

        Py_INCREF(producer);
    }
    else
    {
        producer = PyObject_CallFunction((PyObject *)producer_type, "OO", input, input2);
        if (!producer)
        {
            return NULL;
        }
    }

    SpectralOutput *self = (SpectralOutput *)type->tp_alloc(type, 0);
    if (!self)
    {
        Py_DECREF(producer);
        return NULL;
    }

    self->producer = producer;
    INIT_OBJECT_COMMON_DSP
    asig_multi_output *base;
    if (kind == 0)
    {
        base = &((FFTMain *)producer)->dsp.base;
    }
    else if (kind == 1)
    {
        base = CarToPolMain_get_base(producer);
    }
    else if (kind == 2)
    {
        base = PolToCarMain_get_base(producer);
    }
    else if (kind == 3)
    {
        base = FrameDeltaMain_get_base(producer);
    }
    else if (kind == 4)
    {
        base = FrameAccumMain_get_base(producer);
    }
    else
    {
        base = VectralMain_get_base(producer);
    }


    const asig_stream *source = asig_multi_output_get_output(base, (size_t)channel);
    if (spectral_error(asig_output_init(&self->dsp, base->sr, base->bufsize, source, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(SpectralOutput_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (mul)
    {
        PyObject *result = SpectralOutput_setMul(self, mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = SpectralOutput_setAdd(self, add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    /* A private converter producer follows the lifetime of its selected view. */
    if (private_producer)
    {
        asig_stream_start(&base->stream, 0, 0, 0, 0);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    return (PyObject *)self;
}

static PyObject *FFT_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    return SpectralOutput_new_kind(type, args, kwds, 0);
}

/* Methods of the migrated FFT audio output. */
static PyMethodDef FFT_methods[] = {
    {"getServer", (PyCFunction)SpectralOutput_getServer, METH_NOARGS, "Return server."},
    {"_getStream", (PyCFunction)SpectralOutput_getStream, METH_NOARGS, "Return audio stream."},
    {"play", (PyCFunction)SpectralOutput_play, METH_VARARGS | METH_KEYWORDS, "Start selected output."},
    {"stop", (PyCFunction)SpectralOutput_stop, METH_VARARGS | METH_KEYWORDS, "Stop selected output."},
    {"setMul", (PyCFunction)SpectralOutput_setMul, METH_O, "Set arithmetic parameter."},
    {"setAdd", (PyCFunction)SpectralOutput_setAdd, METH_O, "Set arithmetic parameter."},
    {"setSub", (PyCFunction)SpectralOutput_setSub, METH_O, "Set arithmetic parameter."},
    {"setDiv", (PyCFunction)SpectralOutput_setDiv, METH_O, "Set arithmetic parameter."},
    {NULL}
};

/* Heap type slots for FFT. */
static PyType_Slot FFTType_slots[] = {
    {Py_tp_dealloc, SpectralOutput_dealloc},
    {Py_tp_traverse, SpectralOutput_traverse},
    {Py_tp_clear, SpectralOutput_clear},
    {Py_tp_methods, FFT_methods},
    {Py_tp_getset, SpectralOutput_getset},
    {Py_tp_members, SpectralOutput_members},
    {Py_tp_new, FFT_new},
    {Py_nb_add, SpectralOutput_add},
    {Py_nb_subtract, SpectralOutput_sub},
    {Py_nb_multiply, SpectralOutput_multiply},
    {Py_nb_true_divide, SpectralOutput_div},
    {Py_nb_inplace_add, SpectralOutput_inplace_add},
    {Py_nb_inplace_subtract, SpectralOutput_inplace_sub},
    {Py_nb_inplace_multiply, SpectralOutput_inplace_multiply},
    {Py_nb_inplace_true_divide, SpectralOutput_inplace_div},
    {0, NULL}
};

/* Heap type specification for FFT. */
static PyType_Spec FFTType_spec = {
    "_pyo.FFT_base",
    sizeof(SpectralOutput),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    FFTType_slots
};

PyTypeObject *PyoCreateFFTType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &FFTType_spec, NULL);
}

/* Python-owned inverse transform and its two retained input streams. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter input2;
    asig_ifft dsp;
} IFFT;

static void IFFT_compute(IFFT *self)
{
    asig_ifft_process(&self->dsp);
}

static int IFFT_traverse(IFFT *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->input2.object);
    Py_VISIT(self->input2.stream);
    return 0;
}

static int IFFT_clear(IFFT *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_ifft_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->input2);
    Py_CLEAR(self->server);
    return 0;
}

static void IFFT_dealloc(IFFT *self)
{
    pyo_GC_UNTRACK(self);
    IFFT_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *IFFT_getServer(IFFT *self)
{
    GET_SERVER
}

static PyObject *IFFT_getStream(IFFT *self)
{
    GET_STREAM
}

static PyObject *IFFT_play(IFFT *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *IFFT_stop(IFFT *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *IFFT_setMul(IFFT *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *IFFT_setAdd(IFFT *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *IFFT_setDiv(IFFT *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *IFFT_setSub(IFFT *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *IFFT_multiply(IFFT *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *IFFT_add(IFFT *self, PyObject *arg)
{
    ADD
}

static PyObject *IFFT_sub(IFFT *self, PyObject *arg)
{
    SUB
}

static PyObject *IFFT_div(IFFT *self, PyObject *arg)
{
    DIV
}

static PyObject *IFFT_inplace_multiply(IFFT *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *IFFT_inplace_add(IFFT *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *IFFT_inplace_sub(IFFT *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *IFFT_inplace_div(IFFT *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *IFFT_get_mul(IFFT *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int IFFT_set_mul(IFFT *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = IFFT_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *IFFT_get_add(IFFT *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int IFFT_set_add(IFFT *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = IFFT_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *IFFT_get_input(IFFT *self, void *closure)
{
    return Asig_GetParameter(closure ? &self->input2 : &self->input, 0);
}

static int IFFT_set_input(IFFT *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete transform inputs.");
        return -1;
    }

    AsigParameter next = {NULL, NULL};
    if (spectral_input(&next, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    const asig_stream *real = closure ? self->input.stream->core : next.stream->core;
    const asig_stream *imag = closure ? next.stream->core : self->input2.stream->core;
    if (spectral_error(asig_ifft_set_inputs(&self->dsp, real, imag)) < 0)
    {
        Asig_ClearParameter(&next);
        return -1;
    }

    AsigParameter *reference = closure ? &self->input2 : &self->input;
    AsigParameter previous = *reference;
    *reference = next;
    Asig_ClearParameter(&previous);

    return 0;
}

/* Native arithmetic properties with retained Python source lifetimes. */
static PyGetSetDef IFFT_getset[] = {
    {"inreal", (getter)IFFT_get_input, (setter)IFFT_set_input, NULL, NULL},
    {"inimag", (getter)IFFT_get_input, (setter)IFFT_set_input, NULL, (void *)1},
    {"mul", (getter)IFFT_get_mul, (setter)IFFT_set_mul, NULL, NULL},
    {"add", (getter)IFFT_get_add, (setter)IFFT_set_add, NULL, NULL},
    {NULL}
};

/* Immutable registry and stream ownership for audio bindings. */
static PyMemberDef IFFT_members[] = {
    {"server", T_OBJECT_EX, offsetof(IFFT, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(IFFT, stream), READONLY, "Audio stream."},
    {NULL}
};

static PyObject *IFFT_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *input2, *mul = NULL, *add = NULL;
    int size = 1024, hopsize = 0, wintype = 2;
    static char *keywords[] = {"inreal", "inimag", "size", "hopsize", "wintype", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO|iiiOO",
        keywords,
        &input,
        &input2,
        &size,
        &hopsize,
        &wintype,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    IFFT *self = (IFFT *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP

    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (spectral_input(&self->input, input, frames) < 0 || spectral_input(&self->input2, input2, frames) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_status status = asig_ifft_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        self->input2.stream->core,
        size,
        hopsize,
        (asig_window_type)wintype,
        NULL
    );
    if (spectral_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(IFFT_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (mul)
    {
        PyObject *result = IFFT_setMul(self, mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = IFFT_setAdd(self, add);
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

static PyObject *IFFT_out(IFFT *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *IFFT_setSize(IFFT *self, PyObject *args, PyObject *kwds)
{
    int size, hopsize;
    static char *keywords[] = {"size", "hopsize", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "ii", keywords, &size, &hopsize) ||
        spectral_error(asig_ifft_set_size(&self->dsp, size, hopsize)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *IFFT_setWinType(IFFT *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (value < INT_MIN || value > INT_MAX)
    {
        PyErr_SetString(PyExc_OverflowError, "Window selector exceeds C int range.");
        return NULL;
    }

    asig_ifft_set_window(&self->dsp, (asig_window_type)value);

    Py_RETURN_NONE;
}

/* Methods of the migrated IFFT audio output. */
static PyMethodDef IFFT_methods[] = {
    {"getServer", (PyCFunction)IFFT_getServer, METH_NOARGS, "Return server."},
    {"_getStream", (PyCFunction)IFFT_getStream, METH_NOARGS, "Return audio stream."},
    {"play", (PyCFunction)IFFT_play, METH_VARARGS | METH_KEYWORDS, "Start selected output."},
    {"stop", (PyCFunction)IFFT_stop, METH_VARARGS | METH_KEYWORDS, "Stop selected output."},
    {"setMul", (PyCFunction)IFFT_setMul, METH_O, "Set arithmetic parameter."},
    {"setAdd", (PyCFunction)IFFT_setAdd, METH_O, "Set arithmetic parameter."},
    {"setSub", (PyCFunction)IFFT_setSub, METH_O, "Set arithmetic parameter."},
    {"setDiv", (PyCFunction)IFFT_setDiv, METH_O, "Set arithmetic parameter."},
    {"out", (PyCFunction)IFFT_out, METH_VARARGS | METH_KEYWORDS, "Route to output channel."},
    {"setSize", (PyCFunction)IFFT_setSize, METH_VARARGS | METH_KEYWORDS, "Replace transform size and offset."},
    {"setWinType", (PyCFunction)IFFT_setWinType, METH_O, "Replace window."},
    {NULL}
};

/* Heap type slots for IFFT. */
static PyType_Slot IFFTType_slots[] = {
    {Py_tp_dealloc, IFFT_dealloc},
    {Py_tp_traverse, IFFT_traverse},
    {Py_tp_clear, IFFT_clear},
    {Py_tp_methods, IFFT_methods},
    {Py_tp_getset, IFFT_getset},
    {Py_tp_members, IFFT_members},
    {Py_tp_new, IFFT_new},
    {Py_nb_add, IFFT_add},
    {Py_nb_subtract, IFFT_sub},
    {Py_nb_multiply, IFFT_multiply},
    {Py_nb_true_divide, IFFT_div},
    {Py_nb_inplace_add, IFFT_inplace_add},
    {Py_nb_inplace_subtract, IFFT_inplace_sub},
    {Py_nb_inplace_multiply, IFFT_inplace_multiply},
    {Py_nb_inplace_true_divide, IFFT_inplace_div},
    {0, NULL}
};

/* Heap type specification for IFFT. */
static PyType_Spec IFFTType_spec = {
    "_pyo.IFFT_base",
    sizeof(IFFT),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    IFFTType_slots
};

PyTypeObject *PyoCreateIFFTType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &IFFTType_spec, NULL);
}

/* Python-owned connections and native state for CarToPolMain. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter input;
    AsigParameter input2;
    asig_car_to_pol dsp;
} CarToPolMain;

/* Borrow native producer storage for the shared output adapter. */
static asig_multi_output *CarToPolMain_get_base(PyObject *object)
{
    CarToPolMain *self = (CarToPolMain *)object;
    return &self->dsp.base;
}

static void CarToPolMain_compute(CarToPolMain *self)
{
    asig_car_to_pol_process(&self->dsp);
}

static int CarToPolMain_traverse(CarToPolMain *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->input2.object);
    Py_VISIT(self->input2.stream);
    return 0;
}

static int CarToPolMain_clear(CarToPolMain *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_car_to_pol_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->input2);
    Py_CLEAR(self->server);
    return 0;
}

static void CarToPolMain_dealloc(CarToPolMain *self)
{
    pyo_GC_UNTRACK(self);
    CarToPolMain_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *CarToPolMain_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *input2;
    static char *keywords[] = {"input", "input2", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OO", keywords, &input, &input2))
    {
        return NULL;
    }

    CarToPolMain *self = (CarToPolMain *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP

    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (spectral_input(&self->input, input, frames) < 0 ||
        spectral_input(&self->input2, input2, frames) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_status status = asig_car_to_pol_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        self->input2.stream->core,
        NULL
    );
    if (spectral_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(CarToPolMain_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    return (PyObject *)self;
}

static PyObject *CarToPolMain_play(CarToPolMain *self, PyObject *args, PyObject *kwds)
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

static PyObject *CarToPolMain_stop(CarToPolMain *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *CarToPolMain_getServer(CarToPolMain *self)
{
    GET_SERVER
}

static PyObject *CarToPolMain_getStream(CarToPolMain *self)
{
    GET_STREAM
}

static int CarToPolMain_set_input(CarToPolMain *self, PyObject *value, void *closure)
{
    int second = closure != NULL;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Expected a spectral input stream.");
        return -1;
    }

    AsigParameter next = {NULL, NULL};
    if (spectral_input(&next, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    const asig_stream *first_stream = second ? self->input.stream->core : next.stream->core;
    const asig_stream *second_stream = second ? next.stream->core : self->input2.stream->core;
    asig_status status = asig_car_to_pol_set_inputs(&self->dsp, first_stream, second_stream);
    if (spectral_error(status) < 0)
    {
        Asig_ClearParameter(&next);
        return -1;
    }

    AsigParameter *reference = second ? &self->input2 : &self->input;
    AsigParameter previous = *reference;
    *reference = next;
    Asig_ClearParameter(&previous);

    return 0;
}

static PyObject *CarToPolMain_get_input(CarToPolMain *self, void *closure)
{
    return Asig_GetParameter(closure ? &self->input2 : &self->input, 0);
}

/* Native connections with retained Python source owners. */
static PyGetSetDef CarToPolMain_getset[] = {
    {"input", (getter)CarToPolMain_get_input, (setter)CarToPolMain_set_input, NULL, NULL},
    {"input2", (getter)CarToPolMain_get_input, (setter)CarToPolMain_set_input, NULL, (void *)1},
    {NULL}
};

/* Immutable server and scheduling stream identities for CarToPolMain. */
static PyMemberDef CarToPolMain_members[] = {
    {"server", T_OBJECT_EX, offsetof(CarToPolMain, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(CarToPolMain, stream), READONLY, "Scheduling stream."},
    {NULL}
};

/* Methods of the CarToPolMain processing-only producer. */
static PyMethodDef CarToPolMain_methods[] = {
    {"getServer", (PyCFunction)CarToPolMain_getServer, METH_NOARGS, "Return server."},
    {"_getStream", (PyCFunction)CarToPolMain_getStream, METH_NOARGS, "Return scheduling stream."},
    {"play", (PyCFunction)CarToPolMain_play, METH_VARARGS | METH_KEYWORDS, "Start processing."},
    {"stop", (PyCFunction)CarToPolMain_stop, METH_VARARGS | METH_KEYWORDS, "Stop processing."},
    {NULL}
};

/* Python type metadata for CarToPolMain. */
static PyType_Slot CarToPolMainType_slots[] = {
    {Py_tp_dealloc, CarToPolMain_dealloc},
    {Py_tp_traverse, CarToPolMain_traverse},
    {Py_tp_clear, CarToPolMain_clear},
    {Py_tp_methods, CarToPolMain_methods},
    {Py_tp_members, CarToPolMain_members},
    {Py_tp_getset, CarToPolMain_getset},
    {Py_tp_new, CarToPolMain_new},
    {0, NULL}
};

/* Heap type specification for CarToPolMain. */
static PyType_Spec CarToPolMainType_spec = {
    "_pyo.CarToPolMain_base",
    sizeof(CarToPolMain),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    CarToPolMainType_slots
};

PyTypeObject *PyoCreateCarToPolMainType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &CarToPolMainType_spec, NULL);
}

static PyObject *CarToPol_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    return SpectralOutput_new_kind(type, args, kwds, 1);
}

/* Methods of the migrated CarToPol audio output. */
static PyMethodDef CarToPol_methods[] = {
    {"getServer", (PyCFunction)SpectralOutput_getServer, METH_NOARGS, "Return server."},
    {"_getStream", (PyCFunction)SpectralOutput_getStream, METH_NOARGS, "Return audio stream."},
    {"play", (PyCFunction)SpectralOutput_play, METH_VARARGS | METH_KEYWORDS, "Start selected output."},
    {"stop", (PyCFunction)SpectralOutput_stop, METH_VARARGS | METH_KEYWORDS, "Stop selected output."},
    {"setMul", (PyCFunction)SpectralOutput_setMul, METH_O, "Set arithmetic parameter."},
    {"setAdd", (PyCFunction)SpectralOutput_setAdd, METH_O, "Set arithmetic parameter."},
    {"setSub", (PyCFunction)SpectralOutput_setSub, METH_O, "Set arithmetic parameter."},
    {"setDiv", (PyCFunction)SpectralOutput_setDiv, METH_O, "Set arithmetic parameter."},
    {NULL}
};

/* Heap type slots for CarToPol. */
static PyType_Slot CarToPolType_slots[] = {
    {Py_tp_dealloc, SpectralOutput_dealloc},
    {Py_tp_traverse, SpectralOutput_traverse},
    {Py_tp_clear, SpectralOutput_clear},
    {Py_tp_methods, CarToPol_methods},
    {Py_tp_getset, SpectralOutput_getset},
    {Py_tp_members, SpectralOutput_members},
    {Py_tp_new, CarToPol_new},
    {Py_nb_add, SpectralOutput_add},
    {Py_nb_subtract, SpectralOutput_sub},
    {Py_nb_multiply, SpectralOutput_multiply},
    {Py_nb_true_divide, SpectralOutput_div},
    {Py_nb_inplace_add, SpectralOutput_inplace_add},
    {Py_nb_inplace_subtract, SpectralOutput_inplace_sub},
    {Py_nb_inplace_multiply, SpectralOutput_inplace_multiply},
    {Py_nb_inplace_true_divide, SpectralOutput_inplace_div},
    {0, NULL}
};

/* Heap type specification for CarToPol. */
static PyType_Spec CarToPolType_spec = {
    "_pyo.CarToPol_base",
    sizeof(SpectralOutput),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    CarToPolType_slots
};

PyTypeObject *PyoCreateCarToPolType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &CarToPolType_spec, NULL);
}

/* Python-owned connections and native state for PolToCarMain. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter input;
    AsigParameter input2;
    asig_pol_to_car dsp;
} PolToCarMain;

/* Borrow native producer storage for the shared output adapter. */
static asig_multi_output *PolToCarMain_get_base(PyObject *object)
{
    PolToCarMain *self = (PolToCarMain *)object;
    return &self->dsp.base;
}

static void PolToCarMain_compute(PolToCarMain *self)
{
    asig_pol_to_car_process(&self->dsp);
}

static int PolToCarMain_traverse(PolToCarMain *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->input2.object);
    Py_VISIT(self->input2.stream);
    return 0;
}

static int PolToCarMain_clear(PolToCarMain *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_pol_to_car_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->input2);
    Py_CLEAR(self->server);
    return 0;
}

static void PolToCarMain_dealloc(PolToCarMain *self)
{
    pyo_GC_UNTRACK(self);
    PolToCarMain_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *PolToCarMain_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *input2;
    static char *keywords[] = {"input", "input2", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OO", keywords, &input, &input2))
    {
        return NULL;
    }

    PolToCarMain *self = (PolToCarMain *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP

    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (spectral_input(&self->input, input, frames) < 0 ||
        spectral_input(&self->input2, input2, frames) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_status status = asig_pol_to_car_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        self->input2.stream->core,
        NULL
    );
    if (spectral_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(PolToCarMain_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    return (PyObject *)self;
}

static PyObject *PolToCarMain_play(PolToCarMain *self, PyObject *args, PyObject *kwds)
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

static PyObject *PolToCarMain_stop(PolToCarMain *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *PolToCarMain_getServer(PolToCarMain *self)
{
    GET_SERVER
}

static PyObject *PolToCarMain_getStream(PolToCarMain *self)
{
    GET_STREAM
}

static int PolToCarMain_set_input(PolToCarMain *self, PyObject *value, void *closure)
{
    int second = closure != NULL;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Expected a spectral input stream.");
        return -1;
    }

    AsigParameter next = {NULL, NULL};
    if (spectral_input(&next, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    const asig_stream *first_stream = second ? self->input.stream->core : next.stream->core;
    const asig_stream *second_stream = second ? next.stream->core : self->input2.stream->core;
    asig_status status = asig_pol_to_car_set_inputs(&self->dsp, first_stream, second_stream);
    if (spectral_error(status) < 0)
    {
        Asig_ClearParameter(&next);
        return -1;
    }

    AsigParameter *reference = second ? &self->input2 : &self->input;
    AsigParameter previous = *reference;
    *reference = next;
    Asig_ClearParameter(&previous);

    return 0;
}

static PyObject *PolToCarMain_get_input(PolToCarMain *self, void *closure)
{
    return Asig_GetParameter(closure ? &self->input2 : &self->input, 0);
}

/* Native connections with retained Python source owners. */
static PyGetSetDef PolToCarMain_getset[] = {
    {"input", (getter)PolToCarMain_get_input, (setter)PolToCarMain_set_input, NULL, NULL},
    {"input2", (getter)PolToCarMain_get_input, (setter)PolToCarMain_set_input, NULL, (void *)1},
    {NULL}
};

/* Immutable server and scheduling stream identities for PolToCarMain. */
static PyMemberDef PolToCarMain_members[] = {
    {"server", T_OBJECT_EX, offsetof(PolToCarMain, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(PolToCarMain, stream), READONLY, "Scheduling stream."},
    {NULL}
};

/* Methods of the PolToCarMain processing-only producer. */
static PyMethodDef PolToCarMain_methods[] = {
    {"getServer", (PyCFunction)PolToCarMain_getServer, METH_NOARGS, "Return server."},
    {"_getStream", (PyCFunction)PolToCarMain_getStream, METH_NOARGS, "Return scheduling stream."},
    {"play", (PyCFunction)PolToCarMain_play, METH_VARARGS | METH_KEYWORDS, "Start processing."},
    {"stop", (PyCFunction)PolToCarMain_stop, METH_VARARGS | METH_KEYWORDS, "Stop processing."},
    {NULL}
};

/* Python type metadata for PolToCarMain. */
static PyType_Slot PolToCarMainType_slots[] = {
    {Py_tp_dealloc, PolToCarMain_dealloc},
    {Py_tp_traverse, PolToCarMain_traverse},
    {Py_tp_clear, PolToCarMain_clear},
    {Py_tp_methods, PolToCarMain_methods},
    {Py_tp_members, PolToCarMain_members},
    {Py_tp_getset, PolToCarMain_getset},
    {Py_tp_new, PolToCarMain_new},
    {0, NULL}
};

/* Heap type specification for PolToCarMain. */
static PyType_Spec PolToCarMainType_spec = {
    "_pyo.PolToCarMain_base",
    sizeof(PolToCarMain),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    PolToCarMainType_slots
};

PyTypeObject *PyoCreatePolToCarMainType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &PolToCarMainType_spec, NULL);
}

static PyObject *PolToCar_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    return SpectralOutput_new_kind(type, args, kwds, 2);
}

/* Methods of the migrated PolToCar audio output. */
static PyMethodDef PolToCar_methods[] = {
    {"getServer", (PyCFunction)SpectralOutput_getServer, METH_NOARGS, "Return server."},
    {"_getStream", (PyCFunction)SpectralOutput_getStream, METH_NOARGS, "Return audio stream."},
    {"play", (PyCFunction)SpectralOutput_play, METH_VARARGS | METH_KEYWORDS, "Start selected output."},
    {"stop", (PyCFunction)SpectralOutput_stop, METH_VARARGS | METH_KEYWORDS, "Stop selected output."},
    {"setMul", (PyCFunction)SpectralOutput_setMul, METH_O, "Set arithmetic parameter."},
    {"setAdd", (PyCFunction)SpectralOutput_setAdd, METH_O, "Set arithmetic parameter."},
    {"setSub", (PyCFunction)SpectralOutput_setSub, METH_O, "Set arithmetic parameter."},
    {"setDiv", (PyCFunction)SpectralOutput_setDiv, METH_O, "Set arithmetic parameter."},
    {NULL}
};

/* Heap type slots for PolToCar. */
static PyType_Slot PolToCarType_slots[] = {
    {Py_tp_dealloc, SpectralOutput_dealloc},
    {Py_tp_traverse, SpectralOutput_traverse},
    {Py_tp_clear, SpectralOutput_clear},
    {Py_tp_methods, PolToCar_methods},
    {Py_tp_getset, SpectralOutput_getset},
    {Py_tp_members, SpectralOutput_members},
    {Py_tp_new, PolToCar_new},
    {Py_nb_add, SpectralOutput_add},
    {Py_nb_subtract, SpectralOutput_sub},
    {Py_nb_multiply, SpectralOutput_multiply},
    {Py_nb_true_divide, SpectralOutput_div},
    {Py_nb_inplace_add, SpectralOutput_inplace_add},
    {Py_nb_inplace_subtract, SpectralOutput_inplace_sub},
    {Py_nb_inplace_multiply, SpectralOutput_inplace_multiply},
    {Py_nb_inplace_true_divide, SpectralOutput_inplace_div},
    {0, NULL}
};

/* Heap type specification for PolToCar. */
static PyType_Spec PolToCarType_spec = {
    "_pyo.PolToCar_base",
    sizeof(SpectralOutput),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    PolToCarType_slots
};

PyTypeObject *PyoCreatePolToCarType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &PolToCarType_spec, NULL);
}

/* Snapshot Python lists and resolve all streams before committing a producer connection. */
static int spectral_inputs(
    PyObject *input,
    int overlaps,
    int frames,
    PyObject **objects,
    PyObject **streams,
    const asig_stream ***sources
)
{
    if (!PyList_Check(input) || overlaps <= 0 || PyList_GET_SIZE(input) != overlaps)
    {
        PyErr_SetString(PyExc_ValueError, "Expected one input stream per positive overlap.");

        return -1;
    }

    *objects = PyList_AsTuple(input);
    *streams = PyTuple_New(overlaps);
    *sources = PyMem_Malloc((size_t)overlaps * sizeof(**sources));
    if (!*objects || !*streams || !*sources)
    {
        Py_CLEAR(*objects);
        Py_CLEAR(*streams);
        PyMem_Free(*sources);
        *sources = NULL;
        PyErr_NoMemory();

        return -1;
    }

    for (int j = 0; j < overlaps; j++)
    {
        Stream *stream = Asig_GetStream(PyTuple_GET_ITEM(*objects, j), frames);
        if (!stream)
        {
            Py_CLEAR(*objects);
            Py_CLEAR(*streams);
            PyMem_Free(*sources);
            *sources = NULL;

            return -1;
        }

        PyTuple_SET_ITEM(*streams, j, (PyObject *)stream);
        (*sources)[j] = stream->core;
    }

    return 0;
}

/* Reject integers outside the native dimension range without narrowing them. */
static int spectral_int(PyObject *value, int *result)
{
    long number = PyLong_AsLong(value);
    if (PyErr_Occurred())
    {
        return -1;
    }

    if (number < INT_MIN || number > INT_MAX)
    {
        PyErr_SetString(PyExc_ValueError, "Spectral integer is outside the native range.");

        return -1;
    }

    *result = (int)number;

    return 0;
}

/* Python ownership and native state for FrameDeltaMain. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PyObject *input;
    PyObject *input_streams;
    asig_frame_delta dsp;
} FrameDeltaMain;

static asig_multi_output *FrameDeltaMain_get_base(PyObject *object)
{
    return &((FrameDeltaMain *)object)->dsp.base;
}

static void FrameDeltaMain_compute(FrameDeltaMain *self)
{
    asig_frame_delta_process(&self->dsp);
}

static int FrameDeltaMain_traverse(FrameDeltaMain *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_streams);

    return 0;
}

static int FrameDeltaMain_clear(FrameDeltaMain *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_frame_delta_destroy(&self->dsp);
    Py_CLEAR(self->input);
    Py_CLEAR(self->input_streams);
    Py_CLEAR(self->server);

    return 0;
}

static void FrameDeltaMain_dealloc(FrameDeltaMain *self)
{
    pyo_GC_UNTRACK(self);
    FrameDeltaMain_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *FrameDeltaMain_play(FrameDeltaMain *self, PyObject *args, PyObject *kwds)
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

static PyObject *FrameDeltaMain_stop(FrameDeltaMain *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *FrameDeltaMain_getServer(FrameDeltaMain *self)
{
    GET_SERVER
}

static PyObject *FrameDeltaMain_getStream(FrameDeltaMain *self)
{
    GET_STREAM
}

static int FrameDeltaMain_set_input(FrameDeltaMain *self, PyObject *value, void *closure)
{
    PyObject *objects = NULL, *streams = NULL;
    const asig_stream **sources = NULL;
    if (!value || spectral_inputs(
        value,
        self->dsp.overlaps,
        self->dsp.base.bufsize,
        &objects,
        &streams,
        &sources
    ) < 0)
    {
        if (!value)
        {
            PyErr_SetString(PyExc_TypeError, "Cannot delete input.");
        }

        return -1;
    }

    int result = spectral_error(asig_frame_delta_set_inputs(&self->dsp, sources));
    PyMem_Free(sources);
    if (result < 0)
    {
        Py_DECREF(objects);
        Py_DECREF(streams);

        return -1;
    }

    Py_XSETREF(self->input, objects);
    Py_XSETREF(self->input_streams, streams);

    return 0;
}

static PyObject *FrameDeltaMain_get_input(FrameDeltaMain *self, void *closure)
{
    return PySequence_List(self->input);
}

static PyObject *FrameDeltaMain_setInput(FrameDeltaMain *self, PyObject *arg)
{
    if (FrameDeltaMain_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *FrameDeltaMain_setFrameSize(FrameDeltaMain *self, PyObject *arg)
{
    int size;
    if (spectral_int(arg, &size) < 0 || spectral_error(asig_frame_delta_set_frame_size(&self->dsp, size)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *FrameDeltaMain_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    int size, overlaps;
    /* Public constructor keywords. */
    static char *keywords[] = {"input", "frameSize", "overlaps", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "Oii",
        keywords,
        &input,
        &size,
        &overlaps
    ))
    {
        return NULL;
    }

    FrameDeltaMain *self = (FrameDeltaMain *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    const asig_stream **sources = NULL;
    if (spectral_inputs(input, overlaps, frames, &self->input, &self->input_streams, &sources) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_frame_delta_init(
        &self->dsp,
        asig_server_get_sample_rate(server),
        frames,
        sources,
        size,
        overlaps,
        NULL
    );
    PyMem_Free(sources);
    if (spectral_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(FrameDeltaMain_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Native-backed properties and immutable binding identities for FrameDeltaMain. */
static PyGetSetDef FrameDeltaMain_getset[] = {
    {"input", (getter)FrameDeltaMain_get_input, (setter)FrameDeltaMain_set_input, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for FrameDeltaMain. */
static PyMemberDef FrameDeltaMain_members[] = {
    {"server", T_OBJECT_EX, offsetof(FrameDeltaMain, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(FrameDeltaMain, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for FrameDeltaMain. */
static PyMethodDef FrameDeltaMain_methods[] = {
    {"getServer", (PyCFunction)FrameDeltaMain_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)FrameDeltaMain_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)FrameDeltaMain_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)FrameDeltaMain_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setInput", (PyCFunction)FrameDeltaMain_setInput, METH_O, "setInput."},
    {"setFrameSize", (PyCFunction)FrameDeltaMain_setFrameSize, METH_O, "setFrameSize."},
    {NULL}
};

/* Python heap type slots for FrameDeltaMain. */
static PyType_Slot FrameDeltaMainType_slots[] = {
    {Py_tp_doc, "FrameDeltaMain objects. Compute the phase difference between successive frames."},
    {Py_tp_dealloc, FrameDeltaMain_dealloc},
    {Py_tp_traverse, FrameDeltaMain_traverse},
    {Py_tp_clear, FrameDeltaMain_clear},
    {Py_tp_methods, FrameDeltaMain_methods},
    {Py_tp_members, FrameDeltaMain_members},
    {Py_tp_getset, FrameDeltaMain_getset},
    {Py_tp_new, FrameDeltaMain_new},
    {0, NULL}
};

/* Python heap type specification for FrameDeltaMain. */
static PyType_Spec FrameDeltaMainType_spec = {
    "_pyo.FrameDeltaMain_base", sizeof(FrameDeltaMain), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, FrameDeltaMainType_slots
};

PyTypeObject *PyoCreateFrameDeltaMainType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &FrameDeltaMainType_spec, NULL);
}

static PyObject *FrameDelta_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    return SpectralOutput_new_kind(type, args, kwds, 3);
}

/* Methods of the migrated FrameDelta audio output. */
static PyMethodDef FrameDelta_methods[] = {
    {"getServer", (PyCFunction)SpectralOutput_getServer, METH_NOARGS, "Return server."},
    {"_getStream", (PyCFunction)SpectralOutput_getStream, METH_NOARGS, "Return audio stream."},
    {"play", (PyCFunction)SpectralOutput_play, METH_VARARGS | METH_KEYWORDS, "Start selected output."},
    {"stop", (PyCFunction)SpectralOutput_stop, METH_VARARGS | METH_KEYWORDS, "Stop selected output."},
    {"setMul", (PyCFunction)SpectralOutput_setMul, METH_O, "Set arithmetic parameter."},
    {"setAdd", (PyCFunction)SpectralOutput_setAdd, METH_O, "Set arithmetic parameter."},
    {"setSub", (PyCFunction)SpectralOutput_setSub, METH_O, "Set arithmetic parameter."},
    {"setDiv", (PyCFunction)SpectralOutput_setDiv, METH_O, "Set arithmetic parameter."},
    {NULL}
};

/* Heap type slots for FrameDelta. */
static PyType_Slot FrameDeltaType_slots[] = {
    {Py_tp_dealloc, SpectralOutput_dealloc},
    {Py_tp_traverse, SpectralOutput_traverse},
    {Py_tp_clear, SpectralOutput_clear},
    {Py_tp_methods, FrameDelta_methods},
    {Py_tp_getset, SpectralOutput_getset},
    {Py_tp_members, SpectralOutput_members},
    {Py_tp_new, FrameDelta_new},
    {Py_nb_add, SpectralOutput_add},
    {Py_nb_subtract, SpectralOutput_sub},
    {Py_nb_multiply, SpectralOutput_multiply},
    {Py_nb_true_divide, SpectralOutput_div},
    {Py_nb_inplace_add, SpectralOutput_inplace_add},
    {Py_nb_inplace_subtract, SpectralOutput_inplace_sub},
    {Py_nb_inplace_multiply, SpectralOutput_inplace_multiply},
    {Py_nb_inplace_true_divide, SpectralOutput_inplace_div},
    {0, NULL}
};

/* Heap type specification for FrameDelta. */
static PyType_Spec FrameDeltaType_spec = {
    "_pyo.FrameDelta_base",
    sizeof(SpectralOutput),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    FrameDeltaType_slots
};

PyTypeObject *PyoCreateFrameDeltaType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &FrameDeltaType_spec, NULL);
}

/* Python ownership and native state for FrameAccumMain. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PyObject *input;
    PyObject *input_streams;
    asig_frame_accum dsp;
} FrameAccumMain;

static asig_multi_output *FrameAccumMain_get_base(PyObject *object)
{
    return &((FrameAccumMain *)object)->dsp.base;
}

static void FrameAccumMain_compute(FrameAccumMain *self)
{
    asig_frame_accum_process(&self->dsp);
}

static int FrameAccumMain_traverse(FrameAccumMain *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_streams);

    return 0;
}

static int FrameAccumMain_clear(FrameAccumMain *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_frame_accum_destroy(&self->dsp);
    Py_CLEAR(self->input);
    Py_CLEAR(self->input_streams);
    Py_CLEAR(self->server);

    return 0;
}

static void FrameAccumMain_dealloc(FrameAccumMain *self)
{
    pyo_GC_UNTRACK(self);
    FrameAccumMain_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *FrameAccumMain_play(FrameAccumMain *self, PyObject *args, PyObject *kwds)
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

static PyObject *FrameAccumMain_stop(FrameAccumMain *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *FrameAccumMain_getServer(FrameAccumMain *self)
{
    GET_SERVER
}

static PyObject *FrameAccumMain_getStream(FrameAccumMain *self)
{
    GET_STREAM
}

static int FrameAccumMain_set_input(FrameAccumMain *self, PyObject *value, void *closure)
{
    PyObject *objects = NULL, *streams = NULL;
    const asig_stream **sources = NULL;
    if (!value || spectral_inputs(
        value,
        self->dsp.overlaps,
        self->dsp.base.bufsize,
        &objects,
        &streams,
        &sources
    ) < 0)
    {
        if (!value)
        {
            PyErr_SetString(PyExc_TypeError, "Cannot delete input.");
        }

        return -1;
    }

    int result = spectral_error(asig_frame_accum_set_inputs(&self->dsp, sources));
    PyMem_Free(sources);
    if (result < 0)
    {
        Py_DECREF(objects);
        Py_DECREF(streams);

        return -1;
    }

    Py_XSETREF(self->input, objects);
    Py_XSETREF(self->input_streams, streams);

    return 0;
}

static PyObject *FrameAccumMain_get_input(FrameAccumMain *self, void *closure)
{
    return PySequence_List(self->input);
}

static PyObject *FrameAccumMain_setInput(FrameAccumMain *self, PyObject *arg)
{
    if (FrameAccumMain_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *FrameAccumMain_setFrameSize(FrameAccumMain *self, PyObject *arg)
{
    int size;
    if (spectral_int(arg, &size) < 0 || spectral_error(asig_frame_accum_set_frame_size(&self->dsp, size)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *FrameAccumMain_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    int size, overlaps;
    /* Public constructor keywords. */
    static char *keywords[] = {"input", "framesize", "overlaps", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "Oii",
        keywords,
        &input,
        &size,
        &overlaps
    ))
    {
        return NULL;
    }

    FrameAccumMain *self = (FrameAccumMain *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    const asig_stream **sources = NULL;
    if (spectral_inputs(input, overlaps, frames, &self->input, &self->input_streams, &sources) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_frame_accum_init(
        &self->dsp,
        asig_server_get_sample_rate(server),
        frames,
        sources,
        size,
        overlaps,
        NULL
    );
    PyMem_Free(sources);
    if (spectral_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(FrameAccumMain_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Native-backed properties and immutable binding identities for FrameAccumMain. */
static PyGetSetDef FrameAccumMain_getset[] = {
    {"input", (getter)FrameAccumMain_get_input, (setter)FrameAccumMain_set_input, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for FrameAccumMain. */
static PyMemberDef FrameAccumMain_members[] = {
    {"server", T_OBJECT_EX, offsetof(FrameAccumMain, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(FrameAccumMain, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for FrameAccumMain. */
static PyMethodDef FrameAccumMain_methods[] = {
    {"getServer", (PyCFunction)FrameAccumMain_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)FrameAccumMain_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)FrameAccumMain_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)FrameAccumMain_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setInput", (PyCFunction)FrameAccumMain_setInput, METH_O, "setInput."},
    {"setFrameSize", (PyCFunction)FrameAccumMain_setFrameSize, METH_O, "setFrameSize."},
    {NULL}
};

/* Python heap type slots for FrameAccumMain. */
static PyType_Slot FrameAccumMainType_slots[] = {
    {Py_tp_doc, "FrameAccumMain objects. Integrate the phase difference between successive frames."},
    {Py_tp_dealloc, FrameAccumMain_dealloc},
    {Py_tp_traverse, FrameAccumMain_traverse},
    {Py_tp_clear, FrameAccumMain_clear},
    {Py_tp_methods, FrameAccumMain_methods},
    {Py_tp_members, FrameAccumMain_members},
    {Py_tp_getset, FrameAccumMain_getset},
    {Py_tp_new, FrameAccumMain_new},
    {0, NULL}
};

/* Python heap type specification for FrameAccumMain. */
static PyType_Spec FrameAccumMainType_spec = {
    "_pyo.FrameAccumMain_base", sizeof(FrameAccumMain), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, FrameAccumMainType_slots
};

PyTypeObject *PyoCreateFrameAccumMainType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &FrameAccumMainType_spec, NULL);
}

static PyObject *FrameAccum_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    return SpectralOutput_new_kind(type, args, kwds, 4);
}

/* Methods of the migrated FrameAccum audio output. */
static PyMethodDef FrameAccum_methods[] = {
    {"getServer", (PyCFunction)SpectralOutput_getServer, METH_NOARGS, "Return server."},
    {"_getStream", (PyCFunction)SpectralOutput_getStream, METH_NOARGS, "Return audio stream."},
    {"play", (PyCFunction)SpectralOutput_play, METH_VARARGS | METH_KEYWORDS, "Start selected output."},
    {"stop", (PyCFunction)SpectralOutput_stop, METH_VARARGS | METH_KEYWORDS, "Stop selected output."},
    {"setMul", (PyCFunction)SpectralOutput_setMul, METH_O, "Set arithmetic parameter."},
    {"setAdd", (PyCFunction)SpectralOutput_setAdd, METH_O, "Set arithmetic parameter."},
    {"setSub", (PyCFunction)SpectralOutput_setSub, METH_O, "Set arithmetic parameter."},
    {"setDiv", (PyCFunction)SpectralOutput_setDiv, METH_O, "Set arithmetic parameter."},
    {NULL}
};

/* Heap type slots for FrameAccum. */
static PyType_Slot FrameAccumType_slots[] = {
    {Py_tp_dealloc, SpectralOutput_dealloc},
    {Py_tp_traverse, SpectralOutput_traverse},
    {Py_tp_clear, SpectralOutput_clear},
    {Py_tp_methods, FrameAccum_methods},
    {Py_tp_getset, SpectralOutput_getset},
    {Py_tp_members, SpectralOutput_members},
    {Py_tp_new, FrameAccum_new},
    {Py_nb_add, SpectralOutput_add},
    {Py_nb_subtract, SpectralOutput_sub},
    {Py_nb_multiply, SpectralOutput_multiply},
    {Py_nb_true_divide, SpectralOutput_div},
    {Py_nb_inplace_add, SpectralOutput_inplace_add},
    {Py_nb_inplace_subtract, SpectralOutput_inplace_sub},
    {Py_nb_inplace_multiply, SpectralOutput_inplace_multiply},
    {Py_nb_inplace_true_divide, SpectralOutput_inplace_div},
    {0, NULL}
};

/* Heap type specification for FrameAccum. */
static PyType_Spec FrameAccumType_spec = {
    "_pyo.FrameAccum_base",
    sizeof(SpectralOutput),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    FrameAccumType_slots
};

PyTypeObject *PyoCreateFrameAccumType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &FrameAccumType_spec, NULL);
}

/* Python ownership and native state for VectralMain. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PyObject *input;
    PyObject *input_streams;
    AsigParameter up;
    AsigParameter down;
    AsigParameter damp;
    asig_vectral dsp;
} VectralMain;

static asig_multi_output *VectralMain_get_base(PyObject *object)
{
    return &((VectralMain *)object)->dsp.base;
}

static void VectralMain_compute(VectralMain *self)
{
    asig_vectral_process(&self->dsp);
}

static int VectralMain_traverse(VectralMain *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_streams);
    Py_VISIT(self->up.object);
    Py_VISIT(self->up.stream);
    Py_VISIT(self->down.object);
    Py_VISIT(self->down.stream);
    Py_VISIT(self->damp.object);
    Py_VISIT(self->damp.stream);

    return 0;
}

static int VectralMain_clear(VectralMain *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_vectral_destroy(&self->dsp);
    Py_CLEAR(self->input);
    Py_CLEAR(self->input_streams);
    Asig_ClearParameter(&self->up);
    Asig_ClearParameter(&self->down);
    Asig_ClearParameter(&self->damp);
    Py_CLEAR(self->server);

    return 0;
}

static void VectralMain_dealloc(VectralMain *self)
{
    pyo_GC_UNTRACK(self);
    VectralMain_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *VectralMain_play(VectralMain *self, PyObject *args, PyObject *kwds)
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

static PyObject *VectralMain_stop(VectralMain *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *VectralMain_getServer(VectralMain *self)
{
    GET_SERVER
}

static PyObject *VectralMain_getStream(VectralMain *self)
{
    GET_STREAM
}

static void VectralMain_apply_up(void *object, double value, const asig_stream *source)
{
    spectral_error(asig_vectral_set_up(object, value, source));
}

static PyObject *VectralMain_setUp(VectralMain *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->up, VectralMain_apply_up, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *VectralMain_get_up(VectralMain *self, void *closure)
{
    return Asig_GetParameter(&self->up, self->dsp.up);
}

static int VectralMain_set_up(VectralMain *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete up.");

        return -1;
    }

    PyObject *result = VectralMain_setUp(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void VectralMain_apply_down(void *object, double value, const asig_stream *source)
{
    spectral_error(asig_vectral_set_down(object, value, source));
}

static PyObject *VectralMain_setDown(VectralMain *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->down, VectralMain_apply_down, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *VectralMain_get_down(VectralMain *self, void *closure)
{
    return Asig_GetParameter(&self->down, self->dsp.down);
}

static int VectralMain_set_down(VectralMain *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete down.");

        return -1;
    }

    PyObject *result = VectralMain_setDown(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void VectralMain_apply_damp(void *object, double value, const asig_stream *source)
{
    spectral_error(asig_vectral_set_damp(object, value, source));
}

static PyObject *VectralMain_setDamp(VectralMain *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->damp, VectralMain_apply_damp, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *VectralMain_get_damp(VectralMain *self, void *closure)
{
    return Asig_GetParameter(&self->damp, self->dsp.damp);
}

static int VectralMain_set_damp(VectralMain *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete damp.");

        return -1;
    }

    PyObject *result = VectralMain_setDamp(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static int VectralMain_set_input(VectralMain *self, PyObject *value, void *closure)
{
    PyObject *objects = NULL, *streams = NULL;
    const asig_stream **sources = NULL;
    if (!value || spectral_inputs(
        value,
        self->dsp.overlaps,
        self->dsp.base.bufsize,
        &objects,
        &streams,
        &sources
    ) < 0)
    {
        if (!value)
        {
            PyErr_SetString(PyExc_TypeError, "Cannot delete input.");
        }

        return -1;
    }

    int result = spectral_error(asig_vectral_set_inputs(&self->dsp, sources));
    PyMem_Free(sources);
    if (result < 0)
    {
        Py_DECREF(objects);
        Py_DECREF(streams);

        return -1;
    }

    Py_XSETREF(self->input, objects);
    Py_XSETREF(self->input_streams, streams);

    return 0;
}

static PyObject *VectralMain_get_input(VectralMain *self, void *closure)
{
    return PySequence_List(self->input);
}

static PyObject *VectralMain_setInput(VectralMain *self, PyObject *arg)
{
    if (VectralMain_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *VectralMain_setFrameSize(VectralMain *self, PyObject *arg)
{
    int size;
    if (spectral_int(arg, &size) < 0 || spectral_error(asig_vectral_set_frame_size(&self->dsp, size)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *VectralMain_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    int size, overlaps;
    PyObject *up = NULL;
    PyObject *down = NULL;
    PyObject *damp = NULL;
    /* Public constructor keywords. */
    static char *keywords[] = {"input", "frameSize", "overlaps", "up", "down", "damp", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "Oii|OOO",
        keywords,
        &input,
        &size,
        &overlaps,
        &up,
        &down,
        &damp
    ))
    {
        return NULL;
    }

    VectralMain *self = (VectralMain *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    const asig_stream **sources = NULL;
    if (spectral_inputs(input, overlaps, frames, &self->input, &self->input_streams, &sources) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_vectral_init(
        &self->dsp,
        asig_server_get_sample_rate(server),
        frames,
        sources,
        size,
        overlaps,
        NULL
    );
    PyMem_Free(sources);
    if (spectral_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(VectralMain_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (up)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setUp", up);
    }

    if (down)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDown", down);
    }

    if (damp)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDamp", damp);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Native-backed properties and immutable binding identities for VectralMain. */
static PyGetSetDef VectralMain_getset[] = {
    {"input", (getter)VectralMain_get_input, (setter)VectralMain_set_input, NULL, NULL},
    {"up", (getter)VectralMain_get_up, (setter)VectralMain_set_up, NULL, NULL},
    {"down", (getter)VectralMain_get_down, (setter)VectralMain_set_down, NULL, NULL},
    {"damp", (getter)VectralMain_get_damp, (setter)VectralMain_set_damp, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for VectralMain. */
static PyMemberDef VectralMain_members[] = {
    {"server", T_OBJECT_EX, offsetof(VectralMain, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(VectralMain, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for VectralMain. */
static PyMethodDef VectralMain_methods[] = {
    {"getServer", (PyCFunction)VectralMain_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)VectralMain_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)VectralMain_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)VectralMain_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setInput", (PyCFunction)VectralMain_setInput, METH_O, "setInput."},
    {"setFrameSize", (PyCFunction)VectralMain_setFrameSize, METH_O, "setFrameSize."},
    {"setUp", (PyCFunction)VectralMain_setUp, METH_O, "setUp."},
    {"setDown", (PyCFunction)VectralMain_setDown, METH_O, "setDown."},
    {"setDamp", (PyCFunction)VectralMain_setDamp, METH_O, "setDamp."},
    {NULL}
};

/* Python heap type slots for VectralMain. */
static PyType_Slot VectralMainType_slots[] = {
    {Py_tp_doc, "VectralMain objects. Smoothing between successive magnitude FFT frames."},
    {Py_tp_dealloc, VectralMain_dealloc},
    {Py_tp_traverse, VectralMain_traverse},
    {Py_tp_clear, VectralMain_clear},
    {Py_tp_methods, VectralMain_methods},
    {Py_tp_members, VectralMain_members},
    {Py_tp_getset, VectralMain_getset},
    {Py_tp_new, VectralMain_new},
    {0, NULL}
};

/* Python heap type specification for VectralMain. */
static PyType_Spec VectralMainType_spec = {
    "_pyo.VectralMain_base", sizeof(VectralMain), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, VectralMainType_slots
};

PyTypeObject *PyoCreateVectralMainType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &VectralMainType_spec, NULL);
}

static PyObject *Vectral_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    return SpectralOutput_new_kind(type, args, kwds, 5);
}

/* Methods of the migrated Vectral audio output. */
static PyMethodDef Vectral_methods[] = {
    {"getServer", (PyCFunction)SpectralOutput_getServer, METH_NOARGS, "Return server."},
    {"_getStream", (PyCFunction)SpectralOutput_getStream, METH_NOARGS, "Return audio stream."},
    {"play", (PyCFunction)SpectralOutput_play, METH_VARARGS | METH_KEYWORDS, "Start selected output."},
    {"stop", (PyCFunction)SpectralOutput_stop, METH_VARARGS | METH_KEYWORDS, "Stop selected output."},
    {"setMul", (PyCFunction)SpectralOutput_setMul, METH_O, "Set arithmetic parameter."},
    {"setAdd", (PyCFunction)SpectralOutput_setAdd, METH_O, "Set arithmetic parameter."},
    {"setSub", (PyCFunction)SpectralOutput_setSub, METH_O, "Set arithmetic parameter."},
    {"setDiv", (PyCFunction)SpectralOutput_setDiv, METH_O, "Set arithmetic parameter."},
    {NULL}
};

/* Heap type slots for Vectral. */
static PyType_Slot VectralType_slots[] = {
    {Py_tp_dealloc, SpectralOutput_dealloc},
    {Py_tp_traverse, SpectralOutput_traverse},
    {Py_tp_clear, SpectralOutput_clear},
    {Py_tp_methods, Vectral_methods},
    {Py_tp_getset, SpectralOutput_getset},
    {Py_tp_members, SpectralOutput_members},
    {Py_tp_new, Vectral_new},
    {Py_nb_add, SpectralOutput_add},
    {Py_nb_subtract, SpectralOutput_sub},
    {Py_nb_multiply, SpectralOutput_multiply},
    {Py_nb_true_divide, SpectralOutput_div},
    {Py_nb_inplace_add, SpectralOutput_inplace_add},
    {Py_nb_inplace_subtract, SpectralOutput_inplace_sub},
    {Py_nb_inplace_multiply, SpectralOutput_inplace_multiply},
    {Py_nb_inplace_true_divide, SpectralOutput_inplace_div},
    {0, NULL}
};

/* Heap type specification for Vectral. */
static PyType_Spec VectralType_spec = {
    "_pyo.Vectral_base",
    sizeof(SpectralOutput),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    VectralType_slots
};

PyTypeObject *PyoCreateVectralType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &VectralType_spec, NULL);
}

/* Python ownership and concrete native state for IFFTMatrix. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter index;
    AsigParameter phase;
    MatrixStream * matrix;
    asig_ifft_matrix dsp;
} IFFTMatrix;

static void IFFTMatrix_compute(IFFTMatrix *self)
{
    asig_ifft_matrix_process(&self->dsp);
}

static int IFFTMatrix_traverse(IFFTMatrix *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->index.object);
    Py_VISIT(self->index.stream);
    Py_VISIT(self->phase.object);
    Py_VISIT(self->phase.stream);
    Py_VISIT(self->matrix);

    return 0;
}

static int IFFTMatrix_clear(IFFTMatrix *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_ifft_matrix_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->index);
    Asig_ClearParameter(&self->phase);
    Py_CLEAR(self->matrix);
    Py_CLEAR(self->server);

    return 0;
}

static void IFFTMatrix_dealloc(IFFTMatrix *self)
{
    pyo_GC_UNTRACK(self);
    IFFTMatrix_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *IFFTMatrix_getServer(IFFTMatrix *self)
{
    GET_SERVER
}

static PyObject *IFFTMatrix_getStream(IFFTMatrix *self)
{
    GET_STREAM
}

static PyObject *IFFTMatrix_play(IFFTMatrix *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *IFFTMatrix_stop(IFFTMatrix *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *IFFTMatrix_setMul(IFFTMatrix *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *IFFTMatrix_setAdd(IFFTMatrix *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *IFFTMatrix_setDiv(IFFTMatrix *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *IFFTMatrix_setSub(IFFTMatrix *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *IFFTMatrix_multiply(IFFTMatrix *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *IFFTMatrix_add(IFFTMatrix *self, PyObject *arg)
{
    ADD
}

static PyObject *IFFTMatrix_sub(IFFTMatrix *self, PyObject *arg)
{
    SUB
}

static PyObject *IFFTMatrix_div(IFFTMatrix *self, PyObject *arg)
{
    DIV
}

static PyObject *IFFTMatrix_inplace_multiply(IFFTMatrix *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *IFFTMatrix_inplace_add(IFFTMatrix *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *IFFTMatrix_inplace_sub(IFFTMatrix *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *IFFTMatrix_inplace_div(IFFTMatrix *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *IFFTMatrix_get_mul(IFFTMatrix *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int IFFTMatrix_set_mul(IFFTMatrix *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = IFFTMatrix_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *IFFTMatrix_get_add(IFFTMatrix *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int IFFTMatrix_set_add(IFFTMatrix *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = IFFTMatrix_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *IFFTMatrix_out(IFFTMatrix *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *IFFTMatrix_get_index(IFFTMatrix *self, void *closure)
{
    return Py_NewRef(self->index.object);
}

static int IFFTMatrix_set_index(IFFTMatrix *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete index.");

        return -1;
    }

    if (spectral_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (spectral_error(asig_ifft_matrix_set_inputs(&self->dsp, self->matrix->core, replacement.stream->core, self->dsp.phase)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->index);
    self->index = replacement;

    return 0;
}

static PyObject *IFFTMatrix_setIndex(IFFTMatrix *self, PyObject *arg)
{
    if (IFFTMatrix_set_index(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *IFFTMatrix_get_phase(IFFTMatrix *self, void *closure)
{
    return Py_NewRef(self->phase.object);
}

static int IFFTMatrix_set_phase(IFFTMatrix *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete phase.");

        return -1;
    }

    if (spectral_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (spectral_error(asig_ifft_matrix_set_inputs(&self->dsp, self->matrix->core, self->dsp.index, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->phase);
    self->phase = replacement;

    return 0;
}

static PyObject *IFFTMatrix_setPhase(IFFTMatrix *self, PyObject *arg)
{
    if (IFFTMatrix_set_phase(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *IFFTMatrix_get_matrix(IFFTMatrix *self, void *closure)
{
    return Py_NewRef(self->matrix);
}

static int IFFTMatrix_set_matrix(IFFTMatrix *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete matrix.");

        return -1;
    }

    MatrixStream *replacement = Asig_GetMatrix(value);
    if (!replacement)
    {
        return -1;
    }

    if (spectral_error(asig_ifft_matrix_set_inputs(
        &self->dsp,
        replacement->core,
        self->dsp.index,
        self->dsp.phase
    )) < 0)
    {
        Py_DECREF(replacement);

        return -1;
    }

    Py_SETREF(self->matrix, replacement);

    return 0;
}

static PyObject *IFFTMatrix_setSize(IFFTMatrix *self, PyObject *args, PyObject *kwds)
{
    int size, hopsize;
    static char *keywords[] = {"size", "hopsize", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "ii", keywords, &size, &hopsize) ||
        spectral_error(asig_ifft_matrix_set_size(&self->dsp, size, hopsize)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *IFFTMatrix_setWinType(IFFTMatrix *self, PyObject *arg)
{
    long value = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (value < INT_MIN || value > INT_MAX)
    {
        PyErr_SetString(PyExc_OverflowError, "Window selector exceeds C int range.");
        return NULL;
    }

    asig_ifft_matrix_set_window(&self->dsp, (asig_window_type)value);

    Py_RETURN_NONE;
}

static PyObject *IFFTMatrix_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *matrix, *index, *phase, *mul = NULL, *add = NULL;
    int size = 1024, hopsize = 0, wintype = 2;
    /* Public matrix synthesis constructor keywords. */
    static char *keywords[] = {"matrix", "index", "phase", "size", "hopsize", "wintype", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OOO|iiiOO",
        keywords,
        &matrix,
        &index,
        &phase,
        &size,
        &hopsize,
        &wintype,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    IFFTMatrix *self = (IFFTMatrix *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    self->matrix = Asig_GetMatrix(matrix);
    if (!self->matrix || spectral_input(&self->index, index, frames) < 0 ||
        spectral_input(&self->phase, phase, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_ifft_matrix_init_from_server(
        &self->dsp,
        server,
        self->matrix->core,
        self->index.stream->core,
        self->phase.stream->core,
        size,
        hopsize,
        (asig_window_type)wintype,
        NULL
    );
    if (spectral_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(IFFTMatrix_compute));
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

/* Native-backed properties and immutable binding identities for IFFTMatrix. */
static PyGetSetDef IFFTMatrix_getset[] = {
    {"matrix", (getter)IFFTMatrix_get_matrix, (setter)IFFTMatrix_set_matrix, NULL, NULL},
    {"index", (getter)IFFTMatrix_get_index, (setter)IFFTMatrix_set_index, NULL, NULL},
    {"phase", (getter)IFFTMatrix_get_phase, (setter)IFFTMatrix_set_phase, NULL, NULL},
    {"mul", (getter)IFFTMatrix_get_mul, (setter)IFFTMatrix_set_mul, NULL, NULL},
    {"add", (getter)IFFTMatrix_get_add, (setter)IFFTMatrix_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for IFFTMatrix. */
static PyMemberDef IFFTMatrix_members[] = {
    {"server", T_OBJECT_EX, offsetof(IFFTMatrix, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(IFFTMatrix, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for IFFTMatrix. */
static PyMethodDef IFFTMatrix_methods[] = {
    {"getServer", (PyCFunction)IFFTMatrix_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)IFFTMatrix_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)IFFTMatrix_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)IFFTMatrix_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)IFFTMatrix_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)IFFTMatrix_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)IFFTMatrix_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)IFFTMatrix_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)IFFTMatrix_setSub, METH_O, "setSub."},
    {"setIndex", (PyCFunction)IFFTMatrix_setIndex, METH_O, "setIndex."},
    {"setPhase", (PyCFunction)IFFTMatrix_setPhase, METH_O, "setPhase."},
    {"setSize", (PyCFunction)IFFTMatrix_setSize, METH_VARARGS | METH_KEYWORDS, "setSize."},
    {"setWinType", (PyCFunction)IFFTMatrix_setWinType, METH_O, "setWinType."},
    {NULL}
};

/* Python heap type slots for IFFTMatrix. */
static PyType_Slot IFFTMatrixType_slots[] = {
    {Py_tp_doc, "IFFTMatrix objects. Synthesize audio from a Matrix object."},
    {Py_tp_dealloc, IFFTMatrix_dealloc},
    {Py_tp_traverse, IFFTMatrix_traverse},
    {Py_tp_clear, IFFTMatrix_clear},
    {Py_tp_methods, IFFTMatrix_methods},
    {Py_tp_members, IFFTMatrix_members},
    {Py_tp_getset, IFFTMatrix_getset},
    {Py_tp_new, IFFTMatrix_new},
    {Py_nb_multiply, IFFTMatrix_multiply},
    {Py_nb_add, IFFTMatrix_add},
    {Py_nb_subtract, IFFTMatrix_sub},
    {Py_nb_true_divide, IFFTMatrix_div},
    {Py_nb_inplace_multiply, IFFTMatrix_inplace_multiply},
    {Py_nb_inplace_add, IFFTMatrix_inplace_add},
    {Py_nb_inplace_subtract, IFFTMatrix_inplace_sub},
    {Py_nb_inplace_true_divide, IFFTMatrix_inplace_div},
    {0, NULL}
};

/* Python heap type specification for IFFTMatrix. */
static PyType_Spec IFFTMatrixType_spec = {
    "_pyo.IFFTMatrix_base", sizeof(IFFTMatrix), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, IFFTMatrixType_slots
};

PyTypeObject *PyoCreateIFFTMatrixType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &IFFTMatrixType_spec, NULL);
}

/* Python ownership and concrete native state for CvlVerb. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter bal;
    asig_cvl_verb dsp;
} CvlVerb;

static void CvlVerb_compute(CvlVerb *self)
{
    asig_cvl_verb_process(&self->dsp);
}

static int CvlVerb_traverse(CvlVerb *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->bal.object);
    Py_VISIT(self->bal.stream);

    return 0;
}

static int CvlVerb_clear(CvlVerb *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_cvl_verb_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->bal);
    Py_CLEAR(self->server);

    return 0;
}

static void CvlVerb_dealloc(CvlVerb *self)
{
    pyo_GC_UNTRACK(self);
    CvlVerb_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *CvlVerb_getServer(CvlVerb *self)
{
    GET_SERVER
}

static PyObject *CvlVerb_getStream(CvlVerb *self)
{
    GET_STREAM
}

static PyObject *CvlVerb_play(CvlVerb *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *CvlVerb_stop(CvlVerb *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *CvlVerb_setMul(CvlVerb *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *CvlVerb_setAdd(CvlVerb *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *CvlVerb_setDiv(CvlVerb *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *CvlVerb_setSub(CvlVerb *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *CvlVerb_multiply(CvlVerb *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *CvlVerb_add(CvlVerb *self, PyObject *arg)
{
    ADD
}

static PyObject *CvlVerb_sub(CvlVerb *self, PyObject *arg)
{
    SUB
}

static PyObject *CvlVerb_div(CvlVerb *self, PyObject *arg)
{
    DIV
}

static PyObject *CvlVerb_inplace_multiply(CvlVerb *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *CvlVerb_inplace_add(CvlVerb *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *CvlVerb_inplace_sub(CvlVerb *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *CvlVerb_inplace_div(CvlVerb *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *CvlVerb_get_mul(CvlVerb *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int CvlVerb_set_mul(CvlVerb *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = CvlVerb_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *CvlVerb_get_add(CvlVerb *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int CvlVerb_set_add(CvlVerb *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = CvlVerb_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static void CvlVerb_apply_bal(void *object, double value, const asig_stream *source)
{
    spectral_error(asig_cvl_verb_set_bal(object, value, source));
}

static PyObject *CvlVerb_setBal(CvlVerb *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->bal, CvlVerb_apply_bal, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *CvlVerb_get_bal(CvlVerb *self, void *closure)
{
    return Asig_GetParameter(&self->bal, self->dsp.bal);
}

static int CvlVerb_set_bal(CvlVerb *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete bal.");

        return -1;
    }

    PyObject *result = CvlVerb_setBal(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *CvlVerb_get_input(CvlVerb *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int CvlVerb_set_input(CvlVerb *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (spectral_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (spectral_error(asig_cvl_verb_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *CvlVerb_setInput(CvlVerb *self, PyObject *arg)
{
    if (CvlVerb_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *CvlVerb_out(CvlVerb *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *CvlVerb_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *bal = NULL, *mul = NULL, *add = NULL;
    const char *path;
    Py_ssize_t path_length;
    int size = 1024, channel = 0;
    /* Public convolution constructor keywords. */
    static char *keywords[] = {"input", "impulse", "bal", "size", "chnl", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "Os#|OiiOO",
        keywords,
        &input,
        &path,
        &path_length,
        &bal,
        &size,
        &channel,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    CvlVerb *self = (CvlVerb *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (spectral_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    if (size < frames)
    {
        size = frames;
    }

    int rounded = 2;
    while (rounded < size && rounded <= INT_MAX / 4)
    {
        rounded *= 2;
    }

    if (rounded < size || !asig_fft_size_is_valid(rounded * 2))
    {
        PyErr_SetString(PyExc_ValueError, "Invalid convolution partition size.");
        Py_DECREF(self);

        return NULL;
    }

    asig_soundfile_info info = {0};
    asig_soundfile file = {0};
    asig_status file_status = asig_soundfile_open(&file, path, ASIG_SOUNDFILE_READ, &info, NULL);
    if (file_status != ASIG_OK)
    {
        PyErr_Format(PyExc_OSError, "Cannot open impulse file: %s", path);
        Py_DECREF(self);

        return NULL;
    }

    if (info.frames <= 0 || info.frames > INT_MAX - rounded || info.channels <= 0 ||
        channel < 0 || channel >= info.channels ||
        (uint64_t)info.frames > SIZE_MAX / sizeof(MYFLT) / (unsigned)info.channels)
    {
        asig_soundfile_close(&file);
        PyErr_SetString(PyExc_ValueError, "Invalid impulse dimensions or channel.");
        Py_DECREF(self);

        return NULL;
    }

    size_t count = (size_t)info.frames * info.channels;
    MYFLT *interleaved = PyMem_Malloc(count * sizeof(MYFLT));
    MYFLT *impulse = PyMem_Malloc((size_t)info.frames * sizeof(MYFLT));
    if (!interleaved || !impulse)
    {
        asig_soundfile_close(&file);
        PyMem_Free(interleaved);
        PyMem_Free(impulse);
        PyErr_NoMemory();
        Py_DECREF(self);

        return NULL;
    }

    size_t read = 0;
#ifdef USE_DOUBLE
    file_status = asig_soundfile_read_double(&file, interleaved, (size_t)info.frames, &read);
#else
    file_status = asig_soundfile_read_float(&file, interleaved, (size_t)info.frames, &read);
#endif // USE_DOUBLE
    asig_status close_status = asig_soundfile_close(&file);
    if (file_status != ASIG_OK || read != (size_t)info.frames || close_status != ASIG_OK)
    {
        PyMem_Free(interleaved);
        PyMem_Free(impulse);
        PyErr_SetString(PyExc_OSError, "Incomplete impulse file.");
        Py_DECREF(self);

        return NULL;
    }

    for (size_t i = 0; i < (size_t)info.frames; i++)
    {
        impulse[i] = interleaved[i * info.channels + channel];
    }

    PyMem_Free(interleaved);
    if (info.sample_rate != asig_server_get_sample_rate(server))
    {
        PySys_WriteStdout("CvlVerb warning: Impulse sampling rate does't match the sampling rate of the server.\n");
    }

    asig_status status = asig_cvl_verb_init(
        &self->dsp,
        asig_server_get_sample_rate(server),
        frames,
        self->input.stream->core,
        impulse,
        (size_t)info.frames,
        rounded,
        NULL
    );
    PyMem_Free(impulse);
    if (spectral_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(CvlVerb_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (bal)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setBal", bal);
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

/* Native-backed properties and immutable binding identities for CvlVerb. */
static PyGetSetDef CvlVerb_getset[] = {
    {"input", (getter)CvlVerb_get_input, (setter)CvlVerb_set_input, NULL, NULL},
    {"bal", (getter)CvlVerb_get_bal, (setter)CvlVerb_set_bal, NULL, NULL},
    {"mul", (getter)CvlVerb_get_mul, (setter)CvlVerb_set_mul, NULL, NULL},
    {"add", (getter)CvlVerb_get_add, (setter)CvlVerb_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for CvlVerb. */
static PyMemberDef CvlVerb_members[] = {
    {"server", T_OBJECT_EX, offsetof(CvlVerb, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(CvlVerb, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for CvlVerb. */
static PyMethodDef CvlVerb_methods[] = {
    {"getServer", (PyCFunction)CvlVerb_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)CvlVerb_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)CvlVerb_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)CvlVerb_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)CvlVerb_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)CvlVerb_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)CvlVerb_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)CvlVerb_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)CvlVerb_setSub, METH_O, "setSub."},
    {"setInput", (PyCFunction)CvlVerb_setInput, METH_O, "setInput."},
    {"setBal", (PyCFunction)CvlVerb_setBal, METH_O, "setBal."},
    {NULL}
};

/* Python heap type slots for CvlVerb. */
static PyType_Slot CvlVerbType_slots[] = {
    {Py_tp_doc, "CvlVerb objects. FFT transform."},
    {Py_tp_dealloc, CvlVerb_dealloc},
    {Py_tp_traverse, CvlVerb_traverse},
    {Py_tp_clear, CvlVerb_clear},
    {Py_tp_methods, CvlVerb_methods},
    {Py_tp_members, CvlVerb_members},
    {Py_tp_getset, CvlVerb_getset},
    {Py_tp_new, CvlVerb_new},
    {Py_nb_multiply, CvlVerb_multiply},
    {Py_nb_add, CvlVerb_add},
    {Py_nb_subtract, CvlVerb_sub},
    {Py_nb_true_divide, CvlVerb_div},
    {Py_nb_inplace_multiply, CvlVerb_inplace_multiply},
    {Py_nb_inplace_add, CvlVerb_inplace_add},
    {Py_nb_inplace_subtract, CvlVerb_inplace_sub},
    {Py_nb_inplace_true_divide, CvlVerb_inplace_div},
    {0, NULL}
};

/* Python heap type specification for CvlVerb. */
static PyType_Spec CvlVerbType_spec = {
    "_pyo.CvlVerb_base", sizeof(CvlVerb), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, CvlVerbType_slots
};

PyTypeObject *PyoCreateCvlVerbType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &CvlVerbType_spec, NULL);
}

/* Python ownership and concrete native state for Spectrum. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    int freqone;
    int freqtwo;
    int width;
    int height;
    int fscaling;
    int mscaling;
    MYFLT gain;
    asig_spectrum dsp;
} Spectrum;

static void Spectrum_compute(Spectrum *self)
{
    asig_spectrum_process(&self->dsp);
}

static int Spectrum_traverse(Spectrum *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);

    return 0;
}

static int Spectrum_clear(Spectrum *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_spectrum_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Asig_ClearParameter(&self->input);
    Py_CLEAR(self->server);

    return 0;
}

static void Spectrum_dealloc(Spectrum *self)
{
    pyo_GC_UNTRACK(self);
    Spectrum_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Spectrum_getServer(Spectrum *self)
{
    GET_SERVER
}

static PyObject *Spectrum_getStream(Spectrum *self)
{
    GET_STREAM
}

static PyObject *Spectrum_play(Spectrum *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Spectrum_stop(Spectrum *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Spectrum_get_input(Spectrum *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int Spectrum_set_input(Spectrum *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (spectral_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (spectral_error(asig_spectrum_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *Spectrum_setInput(Spectrum *self, PyObject *arg)
{
    if (Spectrum_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Build one checked presentation tuple without exposing partially allocated objects. */
static int spectrum_point(PyObject *points, int index, int x, int y)
{
    PyObject *point = Py_BuildValue("(ii)", x, y);
    if (!point)
    {
        return -1;
    }

    PyList_SET_ITEM(points, index, point);

    return 0;
}

/* Keep nonfinite or overflowing display coordinates outside integer conversions. */
static int spectrum_pixel(int height, MYFLT magnitude)
{
    if (!isfinite(magnitude))
    {
        return height;
    }

    double pixel = height - trunc((double)magnitude);
    if (pixel < INT_MIN)
    {
        return INT_MIN;
    }

    if (pixel > INT_MAX)
    {
        return INT_MAX;
    }

    return (int)pixel;
}

static PyObject *Spectrum_display(Spectrum *self)
{
    MYFLT frequency_per_bin = self->dsp.base.sr / self->dsp.size;
    int i, b1, b2, bins;
    MYFLT pos, step, iw, mag, h4;
    MYFLT logmin, logrange;
    PyObject *points;

    b1 = (int)(self->freqone / frequency_per_bin);
    b2 = (int)(self->freqtwo / frequency_per_bin);
    bins = b2 - b1;
    step = bins / (MYFLT)(self->width);
    iw = 1.0 / (MYFLT)(self->width);
    h4 = self->height * 0.75;

    points = PyList_New(self->width + 2);
    if (!points)
    {
        return NULL;
    }

    if (spectrum_point(points, 0, 0, self->height) < 0 ||
        spectrum_point(points, self->width + 1, self->width, self->height) < 0)
    {
        Py_DECREF(points);

        return NULL;
    }

    if (!self->fscaling && !self->mscaling)
    {
        for (i = 0; i < self->width; i++)
        {
            pos = i * step + b1;
            mag = (asig_spectrum_get_magnitude(&self->dsp, pos) * self->gain * 4 * h4);
            if (spectrum_point(points, i + 1, i, spectrum_pixel(self->height, mag)) < 0)
            {
                Py_DECREF(points);

                return NULL;
            }
        }
    }
    else if (!self->fscaling && self->mscaling)
    {
        for (i = 0; i < self->width; i++)
        {
            pos = i * step + b1;
            mag = (asig_spectrum_get_magnitude(&self->dsp, pos) * 0.7 * self->gain);
            mag = mag > 0.001 ? mag : 0.001;
            mag = (60.0 + (20.0 * MYLOG10(mag))) * 0.01666 * h4;
            if (spectrum_point(points, i + 1, i, spectrum_pixel(self->height, mag)) < 0)
            {
                Py_DECREF(points);

                return NULL;
            }
        }
    }
    else if (self->fscaling && !self->mscaling)
    {
        if (self->freqone <= 20.0)
        {
            self->freqone = 20.0;
        }

        logmin = MYLOG10(self->freqone);
        logrange = MYLOG10(self->freqtwo) - logmin;

        for (i = 0; i < self->width; i++)
        {
            pos = MYPOW(10.0, i * iw * logrange + logmin) / frequency_per_bin;
            mag = (asig_spectrum_get_magnitude(&self->dsp, pos) * self->gain * 4 * h4);
            if (spectrum_point(points, i + 1, i, spectrum_pixel(self->height, mag)) < 0)
            {
                Py_DECREF(points);

                return NULL;
            }
        }
    }
    else
    {
        if (self->freqone <= 20.0)
        {
            self->freqone = 20.0;
        }

        logmin = MYLOG10(self->freqone);
        logrange = MYLOG10(self->freqtwo) - logmin;

        for (i = 0; i < self->width; i++)
        {
            pos = MYPOW(10.0, i * iw * logrange + logmin) / frequency_per_bin;
            mag = (asig_spectrum_get_magnitude(&self->dsp, pos) * 0.7 * self->gain);
            mag = mag > 0.001 ? mag : 0.001;
            mag = (60.0 + (20.0 * MYLOG10(mag))) * 0.01666 * self->height;
            if (spectrum_point(points, i + 1, i, spectrum_pixel(self->height, mag)) < 0)
            {
                Py_DECREF(points);

                return NULL;
            }
        }
    }

    return points;
}

static PyObject *Spectrum_setLowbound(Spectrum *self, PyObject *arg)
{
    MYFLT frequency_per_bin = self->dsp.base.sr / self->dsp.size;
    MYFLT tmp;

    if (PyNumber_Check(arg))
    {
        tmp = PyFloat_AsDouble(arg);

        if (tmp >= 0.0 && tmp <= 0.5)
        {
            self->freqone = tmp * self->dsp.base.sr;
        }
        else
        {
            self->freqone = 0.0;
        }

    }
    else
    {
        self->freqone = 0.0;
    }

    return PyFloat_FromDouble(MYFLOOR(self->freqone / frequency_per_bin) * frequency_per_bin);
}

static PyObject *Spectrum_getLowfreq(Spectrum *self)
{
    return PyFloat_FromDouble(self->freqone);
}

static PyObject *Spectrum_setHighbound(Spectrum *self, PyObject *arg)
{
    MYFLT frequency_per_bin = self->dsp.base.sr / self->dsp.size;
    MYFLT tmp;

    if (PyNumber_Check(arg))
    {
        tmp = PyFloat_AsDouble(arg);

        if (tmp >= 0.0 && tmp <= 0.5)
        {
            self->freqtwo = tmp * self->dsp.base.sr;
        }
        else
        {
            self->freqtwo = self->dsp.base.sr * 0.5;
        }

    }
    else
    {
        self->freqtwo = self->dsp.base.sr * 0.5;
    }

    return PyFloat_FromDouble(MYFLOOR(self->freqtwo / frequency_per_bin) * frequency_per_bin);
}

static PyObject *Spectrum_getHighfreq(Spectrum *self)
{
    return PyFloat_FromDouble(self->freqtwo);
}

static PyObject *Spectrum_setFscaling(Spectrum *self, PyObject *arg)
{
    if (PyLong_Check(arg))
    {
        self->fscaling = PyLong_AsLong(arg);
    }

    Py_RETURN_NONE;
}

static PyObject *Spectrum_setMscaling(Spectrum *self, PyObject *arg)
{
    if (PyLong_Check(arg))
    {
        self->mscaling = PyLong_AsLong(arg);
    }

    Py_RETURN_NONE;
}

static PyObject *Spectrum_setGain(Spectrum *self, PyObject *arg)
{
    if (PyNumber_Check(arg))
    {
        self->gain = PyFloat_AsDouble(arg);
    }

    Py_RETURN_NONE;
}

static PyObject *Spectrum_setWidth(Spectrum *self, PyObject *arg)
{
    int value;
    if (spectral_int(arg, &value) < 0)
    {
        return NULL;
    }

    if (value <= 0 || value > INT_MAX - 2)
    {
        PyErr_SetString(PyExc_ValueError, "Display dimensions must be positive and representable.");

        return NULL;
    }

    self->width = value;
    Py_RETURN_NONE;
}

static PyObject *Spectrum_setHeight(Spectrum *self, PyObject *arg)
{
    int value;
    if (spectral_int(arg, &value) < 0)
    {
        return NULL;
    }

    if (value <= 0 || value > INT_MAX - 2)
    {
        PyErr_SetString(PyExc_ValueError, "Display dimensions must be positive and representable.");

        return NULL;
    }

    self->height = value;
    Py_RETURN_NONE;
}

static PyObject *Spectrum_setSize(Spectrum *self, PyObject *arg)
{
    int size;
    if (spectral_int(arg, &size) < 0 || spectral_error(asig_spectrum_set_size(&self->dsp, size)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Spectrum_setWinType(Spectrum *self, PyObject *arg)
{
    int window;
    if (spectral_int(arg, &window) < 0 ||
        spectral_error(asig_spectrum_set_window(&self->dsp, (asig_window_type)window)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Spectrum_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    int size = 1024, wintype = 2;
    /* Public spectrum constructor keywords. */
    static char *keywords[] = {"input", "size", "wintype", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|ii", keywords, &input, &size, &wintype))
    {
        return NULL;
    }

    if (size < 2)
    {
        PyErr_SetString(PyExc_ValueError, "Spectrum size must be at least two.");

        return NULL;
    }

    int rounded = 2;
    while (rounded < size && rounded <= INT_MAX / 2)
    {
        rounded *= 2;
    }

    if (rounded < size || !asig_fft_size_is_valid(rounded))
    {
        PyErr_SetString(PyExc_ValueError, "Invalid spectrum size.");

        return NULL;
    }

    Spectrum *self = (Spectrum *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (spectral_input(&self->input, input, frames) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    asig_status status = asig_spectrum_init(
        &self->dsp,
        asig_server_get_sample_rate(server),
        frames,
        self->input.stream->core,
        rounded,
        (asig_window_type)wintype,
        NULL
    );
    if (spectral_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Spectrum_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    self->gain = 1.0;
    self->freqtwo = self->dsp.base.sr * 0.5;
    self->width = 500;
    self->height = 400;
    self->mscaling = 1;
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Native-backed properties and immutable binding identities for Spectrum. */
static PyGetSetDef Spectrum_getset[] = {
    {"input", (getter)Spectrum_get_input, (setter)Spectrum_set_input, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Spectrum. */
static PyMemberDef Spectrum_members[] = {
    {"server", T_OBJECT_EX, offsetof(Spectrum, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(Spectrum, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Spectrum. */
static PyMethodDef Spectrum_methods[] = {
    {"getServer", (PyCFunction)Spectrum_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Spectrum_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Spectrum_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Spectrum_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"display", (PyCFunction)Spectrum_display, METH_NOARGS, "display."},
    {"setSize", (PyCFunction)Spectrum_setSize, METH_O, "setSize."},
    {"setWinType", (PyCFunction)Spectrum_setWinType, METH_O, "setWinType."},
    {"setInput", (PyCFunction)Spectrum_setInput, METH_O, "setInput."},
    {"setLowbound", (PyCFunction)Spectrum_setLowbound, METH_O, "setLowbound."},
    {"getLowfreq", (PyCFunction)Spectrum_getLowfreq, METH_NOARGS, "getLowfreq."},
    {"setHighbound", (PyCFunction)Spectrum_setHighbound, METH_O, "setHighbound."},
    {"getHighfreq", (PyCFunction)Spectrum_getHighfreq, METH_NOARGS, "getHighfreq."},
    {"setWidth", (PyCFunction)Spectrum_setWidth, METH_O, "setWidth."},
    {"setHeight", (PyCFunction)Spectrum_setHeight, METH_O, "setHeight."},
    {"setFscaling", (PyCFunction)Spectrum_setFscaling, METH_O, "setFscaling."},
    {"setMscaling", (PyCFunction)Spectrum_setMscaling, METH_O, "setMscaling."},
    {"setGain", (PyCFunction)Spectrum_setGain, METH_O, "setGain."},
    {NULL}
};

/* Python heap type slots for Spectrum. */
static PyType_Slot SpectrumType_slots[] = {
    {Py_tp_doc, "Spectrum objects. FFT spectrum analyser."},
    {Py_tp_dealloc, Spectrum_dealloc},
    {Py_tp_traverse, Spectrum_traverse},
    {Py_tp_clear, Spectrum_clear},
    {Py_tp_methods, Spectrum_methods},
    {Py_tp_members, Spectrum_members},
    {Py_tp_getset, Spectrum_getset},
    {Py_tp_new, Spectrum_new},
    {0, NULL}
};

/* Python heap type specification for Spectrum. */
static PyType_Spec SpectrumType_spec = {
    "_pyo.Spectrum_base", sizeof(Spectrum), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, SpectrumType_slots
};

PyTypeObject *PyoCreateSpectrumType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SpectrumType_spec, NULL);
}
