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

/* Translate native preparation/connection failures before changing Python references. */
static int bandsplit_status(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid band splitter configuration or connection.");
    }

    return -1;
}

/* Python source/control references and owned native band_splitter producer. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter input;
    AsigParameter q;
    asig_band_splitter dsp;
} BandSplitter;

static void BandSplitter_applyQ(void *context, double value, const asig_stream *source)
{
    asig_band_splitter *self = context;
    asig_status status = source ? asig_band_splitter_set_q_stream(self, source) : asig_band_splitter_set_q(self, value);
    bandsplit_status(status);
}

static void BandSplitter_compute_next_data_frame(BandSplitter *self)
{
    asig_band_splitter_process(&self->dsp);
}

static int BandSplitter_traverse(BandSplitter *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->q.object);
    Py_VISIT(self->q.stream);

    return 0;
}

static int BandSplitter_clear(BandSplitter *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_band_splitter_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->q);
    Py_CLEAR(self->server);

    return 0;
}

static void BandSplitter_dealloc(BandSplitter *self)
{
    pyo_GC_UNTRACK(self);
    BandSplitter_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *BandSplitter_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    int bands = 4;
    MYFLT min_freq = 20, max_freq = 20000;
    PyObject *q = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "bands", "min", "max", "q", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_O_IFFO, keywords, &input, &bands, &min_freq, &max_freq, &q))
    {
        return NULL;
    }

    BandSplitter *self = (BandSplitter *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input.stream = Asig_GetStream(input, frames);
    if (!self->input.stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input.object = Py_NewRef(input);
    asig_status status = asig_band_splitter_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input.stream->core,
        bands,
        min_freq,
        max_freq,
        NULL
    );
    if (bandsplit_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(BandSplitter_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (q)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setQ", q);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

static PyObject *BandSplitter_getServer(BandSplitter *self)
{
    GET_SERVER
}

static PyObject *BandSplitter_getStream(BandSplitter *self)
{
    GET_STREAM
}

static PyObject *BandSplitter_play(BandSplitter *self, PyObject *args, PyObject *kwds)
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

static PyObject *BandSplitter_stop(BandSplitter *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *BandSplitter_getInputAttribute(BandSplitter *self, void *closure)
{
    return Asig_GetParameter(&self->input, 0);
}

static int BandSplitter_setInputAttribute(BandSplitter *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    Stream *stream = Asig_GetStream(value, self->dsp.base.bufsize);
    if (!stream)
    {
        return -1;
    }

    if (bandsplit_status(asig_band_splitter_set_input(&self->dsp, stream->core)) < 0)
    {
        Py_DECREF(stream);

        return -1;
    }

    AsigParameter previous = self->input;
    self->input.object = Py_NewRef(value);
    self->input.stream = stream;
    Asig_ClearParameter(&previous);

    return 0;
}

static PyObject *BandSplitter_setQ(BandSplitter *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->q, BandSplitter_applyQ, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *BandSplitter_getQAttribute(BandSplitter *self, void *closure)
{
    return Asig_GetParameter(&self->q, self->dsp.q);
}

static int BandSplitter_setQAttribute(BandSplitter *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete q.");

        return -1;
    }

    PyObject *result = BandSplitter_setQ(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed input and control properties. */
static PyGetSetDef BandSplitter_getset[] =
{
    {"input", (getter)BandSplitter_getInputAttribute, (setter)BandSplitter_setInputAttribute, NULL, NULL},
    {"q", (getter)BandSplitter_getQAttribute, (setter)BandSplitter_setQAttribute, NULL, NULL},
    {NULL}
};

/* Producer PyMemberDef declarations. */
static PyMemberDef BandSplitter_members[] =
{
    {"server", T_OBJECT_EX, offsetof(BandSplitter, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(BandSplitter, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Producer PyMethodDef declarations. */
static PyMethodDef BandSplitter_methods[] =
{
    {"getServer", (PyCFunction)BandSplitter_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)BandSplitter_getStream, METH_NOARGS, "Returns stream object."},
    {"setQ", (PyCFunction)BandSplitter_setQ, METH_O, "Sets the filters Q."},
    {"play", (PyCFunction)BandSplitter_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)BandSplitter_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {NULL}  /* Sentinel */
};

/* Producer PyType_Slot declarations. */
static PyType_Slot BandSplitterType_slots[] =
{
    {Py_tp_dealloc, BandSplitter_dealloc},
    {Py_tp_doc, "BandSplitter objects. Split audio stream in multiple frequency bands."},
    {Py_tp_traverse, BandSplitter_traverse},
    {Py_tp_clear, BandSplitter_clear},
    {Py_tp_methods, BandSplitter_methods},
    {Py_tp_members, BandSplitter_members},
    {Py_tp_getset, BandSplitter_getset},
    {Py_tp_new, BandSplitter_new},
    {0, NULL}
};

/* Producer PyType_Spec declarations. */
static PyType_Spec BandSplitterType_spec =
{
    "_pyo.BandSplitter_base",
    sizeof(BandSplitter),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    BandSplitterType_slots
};

PyTypeObject *PyoCreateBandSplitterType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &BandSplitterType_spec, NULL);
}

/* Python source/control references and owned native four_band producer. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter input;
    AsigParameter freq1;
    AsigParameter freq2;
    AsigParameter freq3;
    asig_four_band dsp;
} FourBandMain;

static void FourBandMain_applyFreq1(void *context, double value, const asig_stream *source)
{
    asig_four_band *self = context;
    asig_status status = source ? asig_four_band_set_freq1_stream(self, source) : asig_four_band_set_freq1(self, value);
    bandsplit_status(status);
}

static void FourBandMain_applyFreq2(void *context, double value, const asig_stream *source)
{
    asig_four_band *self = context;
    asig_status status = source ? asig_four_band_set_freq2_stream(self, source) : asig_four_band_set_freq2(self, value);
    bandsplit_status(status);
}

static void FourBandMain_applyFreq3(void *context, double value, const asig_stream *source)
{
    asig_four_band *self = context;
    asig_status status = source ? asig_four_band_set_freq3_stream(self, source) : asig_four_band_set_freq3(self, value);
    bandsplit_status(status);
}

static void FourBandMain_compute_next_data_frame(FourBandMain *self)
{
    asig_four_band_process(&self->dsp);
}

static int FourBandMain_traverse(FourBandMain *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->freq1.object);
    Py_VISIT(self->freq1.stream);
    Py_VISIT(self->freq2.object);
    Py_VISIT(self->freq2.stream);
    Py_VISIT(self->freq3.object);
    Py_VISIT(self->freq3.stream);

    return 0;
}

static int FourBandMain_clear(FourBandMain *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_four_band_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->freq1);
    Asig_ClearParameter(&self->freq2);
    Asig_ClearParameter(&self->freq3);
    Py_CLEAR(self->server);

    return 0;
}

static void FourBandMain_dealloc(FourBandMain *self)
{
    pyo_GC_UNTRACK(self);
    FourBandMain_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *FourBandMain_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *freq1 = NULL, *freq2 = NULL, *freq3 = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "freq1", "freq2", "freq3", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OOO", keywords, &input, &freq1, &freq2, &freq3))
    {
        return NULL;
    }

    FourBandMain *self = (FourBandMain *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input.stream = Asig_GetStream(input, frames);
    if (!self->input.stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input.object = Py_NewRef(input);
    asig_status status = asig_four_band_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input.stream->core,
        NULL
    );
    if (bandsplit_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(FourBandMain_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (freq1)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq1", freq1);
    }

    if (freq2)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq2", freq2);
    }

    if (freq3)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setFreq3", freq3);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

static PyObject *FourBandMain_getServer(FourBandMain *self)
{
    GET_SERVER
}

static PyObject *FourBandMain_getStream(FourBandMain *self)
{
    GET_STREAM
}

static PyObject *FourBandMain_play(FourBandMain *self, PyObject *args, PyObject *kwds)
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

static PyObject *FourBandMain_stop(FourBandMain *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *FourBandMain_getInputAttribute(FourBandMain *self, void *closure)
{
    return Asig_GetParameter(&self->input, 0);
}

static int FourBandMain_setInputAttribute(FourBandMain *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    Stream *stream = Asig_GetStream(value, self->dsp.base.bufsize);
    if (!stream)
    {
        return -1;
    }

    if (bandsplit_status(asig_four_band_set_input(&self->dsp, stream->core)) < 0)
    {
        Py_DECREF(stream);

        return -1;
    }

    AsigParameter previous = self->input;
    self->input.object = Py_NewRef(value);
    self->input.stream = stream;
    Asig_ClearParameter(&previous);

    return 0;
}

static PyObject *FourBandMain_setFreq1(FourBandMain *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq1, FourBandMain_applyFreq1, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *FourBandMain_getFreq1Attribute(FourBandMain *self, void *closure)
{
    return Asig_GetParameter(&self->freq1, self->dsp.freq1);
}

static int FourBandMain_setFreq1Attribute(FourBandMain *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq1.");

        return -1;
    }

    PyObject *result = FourBandMain_setFreq1(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *FourBandMain_setFreq2(FourBandMain *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq2, FourBandMain_applyFreq2, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *FourBandMain_getFreq2Attribute(FourBandMain *self, void *closure)
{
    return Asig_GetParameter(&self->freq2, self->dsp.freq2);
}

static int FourBandMain_setFreq2Attribute(FourBandMain *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq2.");

        return -1;
    }

    PyObject *result = FourBandMain_setFreq2(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *FourBandMain_setFreq3(FourBandMain *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->freq3, FourBandMain_applyFreq3, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *FourBandMain_getFreq3Attribute(FourBandMain *self, void *closure)
{
    return Asig_GetParameter(&self->freq3, self->dsp.freq3);
}

static int FourBandMain_setFreq3Attribute(FourBandMain *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete freq3.");

        return -1;
    }

    PyObject *result = FourBandMain_setFreq3(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed input and control properties. */
static PyGetSetDef FourBandMain_getset[] =
{
    {"input", (getter)FourBandMain_getInputAttribute, (setter)FourBandMain_setInputAttribute, NULL, NULL},
    {"freq1", (getter)FourBandMain_getFreq1Attribute, (setter)FourBandMain_setFreq1Attribute, NULL, NULL},
    {"freq2", (getter)FourBandMain_getFreq2Attribute, (setter)FourBandMain_setFreq2Attribute, NULL, NULL},
    {"freq3", (getter)FourBandMain_getFreq3Attribute, (setter)FourBandMain_setFreq3Attribute, NULL, NULL},
    {NULL}
};

/* Producer PyMemberDef declarations. */
static PyMemberDef FourBandMain_members[] =
{
    {"server", T_OBJECT_EX, offsetof(FourBandMain, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(FourBandMain, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Producer PyMethodDef declarations. */
static PyMethodDef FourBandMain_methods[] =
{
    {"getServer", (PyCFunction)FourBandMain_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)FourBandMain_getStream, METH_NOARGS, "Returns stream object."},
    {"setFreq1", (PyCFunction)FourBandMain_setFreq1, METH_O, "Sets the first cutoff frequency."},
    {"setFreq2", (PyCFunction)FourBandMain_setFreq2, METH_O, "Sets the second cutoff frequency."},
    {"setFreq3", (PyCFunction)FourBandMain_setFreq3, METH_O, "Sets the third cutoff frequency."},
    {"play", (PyCFunction)FourBandMain_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)FourBandMain_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {NULL}  /* Sentinel */
};

/* Producer PyType_Slot declarations. */
static PyType_Slot FourBandMainType_slots[] =
{
    {Py_tp_dealloc, FourBandMain_dealloc},
    {Py_tp_doc, "FourBandMain objects. Split audio stream in four flat frequency and phase bands."},
    {Py_tp_traverse, FourBandMain_traverse},
    {Py_tp_clear, FourBandMain_clear},
    {Py_tp_methods, FourBandMain_methods},
    {Py_tp_members, FourBandMain_members},
    {Py_tp_getset, FourBandMain_getset},
    {Py_tp_new, FourBandMain_new},
    {0, NULL}
};

/* Producer PyType_Spec declarations. */
static PyType_Spec FourBandMainType_spec =
{
    "_pyo.FourBandMain_base",
    sizeof(FourBandMain),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    FourBandMainType_slots
};

PyTypeObject *PyoCreateFourBandMainType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &FourBandMainType_spec, NULL);
}

/* Python source/control references and owned native multi_band producer. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter input;
    asig_multi_band dsp;
} MultiBandMain;

static void MultiBandMain_compute_next_data_frame(MultiBandMain *self)
{
    asig_multi_band_process(&self->dsp);
}

static int MultiBandMain_traverse(MultiBandMain *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);

    return 0;
}

static int MultiBandMain_clear(MultiBandMain *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_multi_band_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Py_CLEAR(self->server);

    return 0;
}

static void MultiBandMain_dealloc(MultiBandMain *self)
{
    pyo_GC_UNTRACK(self);
    MultiBandMain_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *MultiBandMain_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    int bands;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "num", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "Oi", keywords, &input, &bands))
    {
        return NULL;
    }

    MultiBandMain *self = (MultiBandMain *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input.stream = Asig_GetStream(input, frames);
    if (!self->input.stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input.object = Py_NewRef(input);
    asig_status status = asig_multi_band_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input.stream->core,
        bands,
        NULL
    );
    if (bandsplit_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MultiBandMain_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

static PyObject *MultiBandMain_getServer(MultiBandMain *self)
{
    GET_SERVER
}

static PyObject *MultiBandMain_getStream(MultiBandMain *self)
{
    GET_STREAM
}

static PyObject *MultiBandMain_play(MultiBandMain *self, PyObject *args, PyObject *kwds)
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

static PyObject *MultiBandMain_stop(MultiBandMain *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *MultiBandMain_getInputAttribute(MultiBandMain *self, void *closure)
{
    return Asig_GetParameter(&self->input, 0);
}

static int MultiBandMain_setInputAttribute(MultiBandMain *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    Stream *stream = Asig_GetStream(value, self->dsp.base.bufsize);
    if (!stream)
    {
        return -1;
    }

    if (bandsplit_status(asig_multi_band_set_input(&self->dsp, stream->core)) < 0)
    {
        Py_DECREF(stream);

        return -1;
    }

    AsigParameter previous = self->input;
    self->input.object = Py_NewRef(value);
    self->input.stream = stream;
    Asig_ClearParameter(&previous);

    return 0;
}

static PyObject *MultiBandMain_setFrequencies(MultiBandMain *self, PyObject *arg)
{
    int count = (int)self->dsp.base.output_count - 1;
    if (PyList_Check(arg) && PyList_GET_SIZE(arg) == count)
    {
        double frequencies[15];
        for (int i = 0; i < count; ++i)
        {
            frequencies[i] = PyFloat_AsDouble(PyList_GET_ITEM(arg, i));
            if (PyErr_Occurred())
            {
                return NULL;
            }
        }

        if (bandsplit_status(asig_multi_band_set_frequencies(&self->dsp, frequencies, (size_t)count)) < 0)
        {
            return NULL;
        }
    }

    Py_RETURN_NONE;
}

/* Native-backed input and control properties. */
static PyGetSetDef MultiBandMain_getset[] =
{
    {"input", (getter)MultiBandMain_getInputAttribute, (setter)MultiBandMain_setInputAttribute, NULL, NULL},
    {NULL}
};

/* Producer PyMemberDef declarations. */
static PyMemberDef MultiBandMain_members[] =
{
    {"server", T_OBJECT_EX, offsetof(MultiBandMain, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(MultiBandMain, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Producer PyMethodDef declarations. */
static PyMethodDef MultiBandMain_methods[] =
{
    {"getServer", (PyCFunction)MultiBandMain_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)MultiBandMain_getStream, METH_NOARGS, "Returns stream object."},
    {"setFrequencies", (PyCFunction)MultiBandMain_setFrequencies, METH_O, "Sets new filter cutoff frequencies."},
    {"play", (PyCFunction)MultiBandMain_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)MultiBandMain_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {NULL}  /* Sentinel */
};

/* Producer PyType_Slot declarations. */
static PyType_Slot MultiBandMainType_slots[] =
{
    {Py_tp_dealloc, MultiBandMain_dealloc},
    {Py_tp_doc, "MultiBandMain objects. Split audio stream in four flat frequency and phase bands."},
    {Py_tp_traverse, MultiBandMain_traverse},
    {Py_tp_clear, MultiBandMain_clear},
    {Py_tp_methods, MultiBandMain_methods},
    {Py_tp_members, MultiBandMain_members},
    {Py_tp_getset, MultiBandMain_getset},
    {Py_tp_new, MultiBandMain_new},
    {0, NULL}
};

/* Producer PyType_Spec declarations. */
static PyType_Spec MultiBandMainType_spec =
{
    "_pyo.MultiBandMain_base",
    sizeof(MultiBandMain),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MultiBandMainType_slots
};

PyTypeObject *PyoCreateMultiBandMainType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MultiBandMainType_spec, NULL);
}

/* Python producer reference and owned native output view, shared by the three band view types. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_output dsp;
} BandOutput;

static void BandOutput_compute_next_data_frame(BandOutput *self)
{
    asig_output_process(&self->dsp);
}

static int BandOutput_traverse(BandOutput *self, visitproc visit, void *arg)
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

static int BandOutput_clear(BandOutput *self)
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
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->producer);

    return 0;
}

static void BandOutput_dealloc(BandOutput *self)
{
    pyo_GC_UNTRACK(self);
    BandOutput_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *BandOutput_getServer(BandOutput *self)
{
    GET_SERVER
}

static PyObject *BandOutput_getStream(BandOutput *self)
{
    GET_STREAM
}

static PyObject *BandOutput_setMul(BandOutput *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *BandOutput_setAdd(BandOutput *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *BandOutput_setSub(BandOutput *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *BandOutput_setDiv(BandOutput *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *BandOutput_play(BandOutput *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *BandOutput_out(BandOutput *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *BandOutput_stop(BandOutput *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *BandOutput_multiply(BandOutput *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *BandOutput_inplace_multiply(BandOutput *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *BandOutput_add(BandOutput *self, PyObject *arg)
{
    ADD
}

static PyObject *BandOutput_inplace_add(BandOutput *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *BandOutput_sub(BandOutput *self, PyObject *arg)
{
    SUB
}

static PyObject *BandOutput_inplace_sub(BandOutput *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *BandOutput_div(BandOutput *self, PyObject *arg)
{
    DIV
}

static PyObject *BandOutput_inplace_div(BandOutput *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *BandOutput_getMulAttribute(BandOutput *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int BandOutput_setMulAttribute(BandOutput *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = BandOutput_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *BandOutput_getAddAttribute(BandOutput *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int BandOutput_setAddAttribute(BandOutput *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = BandOutput_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef BandOutput_getset[] =
{
    {"mul", (getter)BandOutput_getMulAttribute, (setter)BandOutput_setMulAttribute, NULL, NULL},
    {"add", (getter)BandOutput_getAddAttribute, (setter)BandOutput_setAddAttribute, NULL, NULL},
    {NULL}
};


static PyObject *BandSplit_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    PyObject *mul = NULL, *add = NULL;

    /* Preserve the public producer keyword used by the existing Python facade. */
    static char *keywords[] = {"mainSplitter", "chnl", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|iOO", keywords, &producer, &channel, &mul, &add))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_BANDSPLITTER)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected an initialized BandSplitter producer.");

        return NULL;
    }

    BandSplitter *main = (BandSplitter *)producer;
    const asig_stream *source = channel < 0 ? NULL : asig_band_splitter_get_output(&main->dsp, (size_t)channel);
    if (!source)
    {
        PyErr_SetString(PyExc_ValueError, "Band channel is outside the producer's output range.");

        return NULL;
    }

    BandOutput *self = (BandOutput *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (self->server != main->server)
    {
        PyErr_SetString(PyExc_ValueError, "The band producer belongs to another server.");
        Py_DECREF(self);

        return NULL;
    }

    self->producer = Py_NewRef(producer);
    asig_status status = asig_output_init(
        &self->dsp,
        main->dsp.base.sr,
        main->dsp.base.bufsize,
        source,
        NULL
    );
    if (bandsplit_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(BandOutput_compute_next_data_frame));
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

/* Band view PyMemberDef declarations. */
static PyMemberDef BandSplit_members[] =
{
    {"server", T_OBJECT_EX, offsetof(BandOutput, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(BandOutput, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Band view PyMethodDef declarations. */
static PyMethodDef BandSplit_methods[] =
{
    {"getServer", (PyCFunction)BandOutput_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)BandOutput_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)BandOutput_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)BandOutput_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)BandOutput_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)BandOutput_setMul, METH_O, "Sets BandSplit mul factor."},
    {"setAdd", (PyCFunction)BandOutput_setAdd, METH_O, "Sets BandSplit add factor."},
    {"setSub", (PyCFunction)BandOutput_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)BandOutput_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Band view PyType_Slot declarations. */
static PyType_Slot BandSplitType_slots[] =
{
    {Py_tp_dealloc, BandOutput_dealloc},
    {Py_tp_doc, "BandSplit objects. Reads one band from a BandSplitter process."},
    {Py_tp_traverse, BandOutput_traverse},
    {Py_tp_clear, BandOutput_clear},
    {Py_tp_methods, BandSplit_methods},
    {Py_tp_members, BandSplit_members},
    {Py_tp_getset, BandOutput_getset},
    {Py_nb_add, BandOutput_add},
    {Py_nb_subtract, BandOutput_sub},
    {Py_nb_multiply, BandOutput_multiply},
    {Py_nb_true_divide, BandOutput_div},
    {Py_nb_inplace_add, BandOutput_inplace_add},
    {Py_nb_inplace_subtract, BandOutput_inplace_sub},
    {Py_nb_inplace_multiply, BandOutput_inplace_multiply},
    {Py_nb_inplace_true_divide, BandOutput_inplace_div},
    {Py_tp_new, BandSplit_new},
    {0, NULL}
};

/* Band view PyType_Spec declarations. */
static PyType_Spec BandSplitType_spec =
{
    "_pyo.BandSplit_base",
    sizeof(BandOutput),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    BandSplitType_slots
};

PyTypeObject *PyoCreateBandSplitType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &BandSplitType_spec, NULL);
}

static PyObject *FourBand_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    PyObject *mul = NULL, *add = NULL;

    /* Preserve the public producer keyword used by the existing Python facade. */
    static char *keywords[] = {"mainSplitter", "chnl", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|iOO", keywords, &producer, &channel, &mul, &add))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_FOURBAND_MAIN)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected an initialized FourBandMain producer.");

        return NULL;
    }

    FourBandMain *main = (FourBandMain *)producer;
    const asig_stream *source = channel < 0 ? NULL : asig_four_band_get_output(&main->dsp, (size_t)channel);
    if (!source)
    {
        PyErr_SetString(PyExc_ValueError, "Band channel is outside the producer's output range.");

        return NULL;
    }

    BandOutput *self = (BandOutput *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (self->server != main->server)
    {
        PyErr_SetString(PyExc_ValueError, "The band producer belongs to another server.");
        Py_DECREF(self);

        return NULL;
    }

    self->producer = Py_NewRef(producer);
    asig_status status = asig_output_init(
        &self->dsp,
        main->dsp.base.sr,
        main->dsp.base.bufsize,
        source,
        NULL
    );
    if (bandsplit_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(BandOutput_compute_next_data_frame));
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

/* Band view PyMemberDef declarations. */
static PyMemberDef FourBand_members[] =
{
    {"server", T_OBJECT_EX, offsetof(BandOutput, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(BandOutput, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Band view PyMethodDef declarations. */
static PyMethodDef FourBand_methods[] =
{
    {"getServer", (PyCFunction)BandOutput_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)BandOutput_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)BandOutput_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)BandOutput_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)BandOutput_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)BandOutput_setMul, METH_O, "Sets FourBand mul factor."},
    {"setAdd", (PyCFunction)BandOutput_setAdd, METH_O, "Sets FourBand add factor."},
    {"setSub", (PyCFunction)BandOutput_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)BandOutput_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Band view PyType_Slot declarations. */
static PyType_Slot FourBandType_slots[] =
{
    {Py_tp_dealloc, BandOutput_dealloc},
    {Py_tp_doc, "FourBand objects. Reads one band from a FourBandMain process."},
    {Py_tp_traverse, BandOutput_traverse},
    {Py_tp_clear, BandOutput_clear},
    {Py_tp_methods, FourBand_methods},
    {Py_tp_members, FourBand_members},
    {Py_tp_getset, BandOutput_getset},
    {Py_nb_add, BandOutput_add},
    {Py_nb_subtract, BandOutput_sub},
    {Py_nb_multiply, BandOutput_multiply},
    {Py_nb_true_divide, BandOutput_div},
    {Py_nb_inplace_add, BandOutput_inplace_add},
    {Py_nb_inplace_subtract, BandOutput_inplace_sub},
    {Py_nb_inplace_multiply, BandOutput_inplace_multiply},
    {Py_nb_inplace_true_divide, BandOutput_inplace_div},
    {Py_tp_new, FourBand_new},
    {0, NULL}
};

/* Band view PyType_Spec declarations. */
static PyType_Spec FourBandType_spec =
{
    "_pyo.FourBand_base",
    sizeof(BandOutput),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    FourBandType_slots
};

PyTypeObject *PyoCreateFourBandType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &FourBandType_spec, NULL);
}

static PyObject *MultiBand_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    PyObject *mul = NULL, *add = NULL;

    /* Preserve the public producer keyword used by the existing Python facade. */
    static char *keywords[] = {"mainSplitter", "chnl", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|iOO", keywords, &producer, &channel, &mul, &add))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_MULTIBAND_MAIN)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected an initialized MultiBandMain producer.");

        return NULL;
    }

    MultiBandMain *main = (MultiBandMain *)producer;
    const asig_stream *source = channel < 0 ? NULL : asig_multi_band_get_output(&main->dsp, (size_t)channel);
    if (!source)
    {
        PyErr_SetString(PyExc_ValueError, "Band channel is outside the producer's output range.");

        return NULL;
    }

    BandOutput *self = (BandOutput *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (self->server != main->server)
    {
        PyErr_SetString(PyExc_ValueError, "The band producer belongs to another server.");
        Py_DECREF(self);

        return NULL;
    }

    self->producer = Py_NewRef(producer);
    asig_status status = asig_output_init(
        &self->dsp,
        main->dsp.base.sr,
        main->dsp.base.bufsize,
        source,
        NULL
    );
    if (bandsplit_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(BandOutput_compute_next_data_frame));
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

/* Band view PyMemberDef declarations. */
static PyMemberDef MultiBand_members[] =
{
    {"server", T_OBJECT_EX, offsetof(BandOutput, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(BandOutput, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Band view PyMethodDef declarations. */
static PyMethodDef MultiBand_methods[] =
{
    {"getServer", (PyCFunction)BandOutput_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)BandOutput_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)BandOutput_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)BandOutput_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)BandOutput_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)BandOutput_setMul, METH_O, "Sets MultiBand mul factor."},
    {"setAdd", (PyCFunction)BandOutput_setAdd, METH_O, "Sets MultiBand add factor."},
    {"setSub", (PyCFunction)BandOutput_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)BandOutput_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Band view PyType_Slot declarations. */
static PyType_Slot MultiBandType_slots[] =
{
    {Py_tp_dealloc, BandOutput_dealloc},
    {Py_tp_doc, "MultiBand objects. Reads one band from a MultiBandMain process."},
    {Py_tp_traverse, BandOutput_traverse},
    {Py_tp_clear, BandOutput_clear},
    {Py_tp_methods, MultiBand_methods},
    {Py_tp_members, MultiBand_members},
    {Py_tp_getset, BandOutput_getset},
    {Py_nb_add, BandOutput_add},
    {Py_nb_subtract, BandOutput_sub},
    {Py_nb_multiply, BandOutput_multiply},
    {Py_nb_true_divide, BandOutput_div},
    {Py_nb_inplace_add, BandOutput_inplace_add},
    {Py_nb_inplace_subtract, BandOutput_inplace_sub},
    {Py_nb_inplace_multiply, BandOutput_inplace_multiply},
    {Py_nb_inplace_true_divide, BandOutput_inplace_div},
    {Py_tp_new, MultiBand_new},
    {0, NULL}
};

/* Band view PyType_Spec declarations. */
static PyType_Spec MultiBandType_spec =
{
    "_pyo.MultiBand_base",
    sizeof(BandOutput),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MultiBandType_slots
};

PyTypeObject *PyoCreateMultiBandType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MultiBandType_spec, NULL);
}
