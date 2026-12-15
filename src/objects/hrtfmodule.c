/**************************************************************************
 * Copyright 2009-2018 Olivier Belanger                                   *
 *                                                                        *
 * self file is part of pyo, a python module to help digital signal       *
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

static int hrtf_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid HRTF configuration, component or stream connection.");
    }

    return -1;
}

/* Python identity and owned immutable native HRTF dataset. */
typedef struct
{
    PyObject_HEAD
    asig_hrtf_data dsp;
} HRTFData;

static int HRTFData_traverse(HRTFData *self, visitproc visit, void *arg)
{
    return 0;
}

static int HRTFData_clear(HRTFData *self)
{
    return 0;
}

static void HRTFData_dealloc(HRTFData *self)
{
    pyo_GC_UNTRACK(self);
    asig_hrtf_data_destroy(&self->dsp);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

/* Snapshot and validate one sequence dimension before reading its items. */
static PyObject *hrtf_sequence(PyObject *value, Py_ssize_t expected)
{
    PyObject *snapshot = PySequence_Tuple(value);
    if (!snapshot)
    {
        return NULL;
    }

    if (PyTuple_GET_SIZE(snapshot) < expected)
    {
        Py_DECREF(snapshot);
        PyErr_SetString(PyExc_ValueError, "HRTF data requires two ears, fourteen rows and complete measured impulses.");

        return NULL;
    }

    return snapshot;
}

static PyObject *HRTFData_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *impulses;
    int length = 128;
    /* Existing data constructor keywords. */
    static char *keywords[] = {"path", "length", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &impulses, &length))
    {
        return NULL;
    }

    if (!asig_hrtf_data_length_is_valid(length))
    {
        PyErr_SetString(
            PyExc_ValueError,
            "HRTF impulse length must be a supported power of two of at least eight samples."
        );

        return NULL;
    }

    PyObject *ears = hrtf_sequence(impulses, 2);
    if (!ears)
    {
        return NULL;
    }

    size_t measured = 0;
    for (int row = 0; row < 14; row++)
    {
        measured += (size_t)asig_hrtf_data_row_count(row);
    }

    size_t ear_samples = measured * (size_t)length;
    asig_sample *samples = PyMem_Malloc(ear_samples * 2 * sizeof(asig_sample));
    if (!samples)
    {
        Py_DECREF(ears);

        return PyErr_NoMemory();
    }

    size_t offset = 0;
    for (int ear = 0; ear < 2; ear++)
    {
        PyObject *rows = hrtf_sequence(PyTuple_GET_ITEM(ears, ear), 14);
        if (!rows)
        {
            goto failed;
        }

        for (int row = 0; row < 14; row++)
        {
            int count = asig_hrtf_data_row_count(row);
            PyObject *directions = hrtf_sequence(PyTuple_GET_ITEM(rows, row), count);
            if (!directions)
            {
                Py_DECREF(rows);
                goto failed;
            }

            for (int direction = 0; direction < count; direction++)
            {
                PyObject *values = hrtf_sequence(PyTuple_GET_ITEM(directions, direction), length);
                if (!values)
                {
                    Py_DECREF(directions);
                    Py_DECREF(rows);
                    goto failed;
                }

                for (int sample = 0; sample < length; sample++)
                {
                    samples[offset++] = PyFloat_AsDouble(PyTuple_GET_ITEM(values, sample));
                    if (PyErr_Occurred())
                    {
                        Py_DECREF(values);
                        Py_DECREF(directions);
                        Py_DECREF(rows);
                        goto failed;
                    }
                }

                Py_DECREF(values);
            }

            Py_DECREF(directions);
        }

        Py_DECREF(rows);
    }

    HRTFData *self = (HRTFData *)type->tp_alloc(type, 0);
    if (!self)
    {
        goto failed;
    }

    if (hrtf_error(asig_hrtf_data_init(&self->dsp, length, samples, samples + ear_samples, NULL)) < 0)
    {
        Py_DECREF(self);
        goto failed;
    }

    PyMem_Free(samples);
    Py_DECREF(ears);

    return (PyObject *)self;

failed:
    PyMem_Free(samples);
    Py_DECREF(ears);

    return NULL;
}

/* HRTF dataset Python lifecycle and constructor. */
static PyType_Slot HRTFDataType_slots[] = {
    {Py_tp_doc, "Owned prepared HRTF impulse dataset."},
    {Py_tp_dealloc, HRTFData_dealloc},
    {Py_tp_traverse, HRTFData_traverse},
    {Py_tp_clear, HRTFData_clear},
    {Py_tp_new, HRTFData_new},
    {0, NULL}
};

/* HRTF dataset Python type definition. */
static PyType_Spec HRTFDataType_spec = {
    "_pyo.HRTFData_base", sizeof(HRTFData), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, HRTFDataType_slots
};

PyTypeObject *PyoCreateHRTFDataType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &HRTFDataType_spec, NULL);
}

static int hrtf_input(AsigParameter *reference, PyObject *object, int frames)
{
    reference->stream = Asig_GetStream(object, frames);
    if (!reference->stream)
    {
        return -1;
    }

    reference->object = Py_NewRef(object);

    return 0;
}

/* Python provider owners and concrete native stereo producer. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter input;
    HRTFData *hrtfdata;
    AsigParameter azi;
    AsigParameter ele;
    asig_hrtf dsp;
} HRTFSpatter;

static void HRTFSpatter_compute(HRTFSpatter *self)
{
    asig_hrtf_process(&self->dsp);
}

static int HRTFSpatter_traverse(HRTFSpatter *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);

    Py_VISIT(self->azi.object);
    Py_VISIT(self->azi.stream);
    Py_VISIT(self->ele.object);
    Py_VISIT(self->ele.stream);
    Py_VISIT(self->hrtfdata);

    return 0;
}

static int HRTFSpatter_clear(HRTFSpatter *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_hrtf_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->azi);
    Asig_ClearParameter(&self->ele);
    Py_CLEAR(self->hrtfdata);
    Py_CLEAR(self->server);

    return 0;
}

static void HRTFSpatter_dealloc(HRTFSpatter *self)
{
    pyo_GC_UNTRACK(self);
    HRTFSpatter_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *HRTFSpatter_play(HRTFSpatter *self, PyObject *args, PyObject *kwds)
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

static PyObject *HRTFSpatter_stop(HRTFSpatter *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *HRTFSpatter_getServer(HRTFSpatter *self)
{
    GET_SERVER
}

static PyObject *HRTFSpatter_getStream(HRTFSpatter *self)
{
    GET_STREAM
}

static PyObject *HRTFSpatter_get_input(HRTFSpatter *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int HRTFSpatter_set_input(HRTFSpatter *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (hrtf_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (hrtf_error(asig_hrtf_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *HRTFSpatter_setInput(HRTFSpatter *self, PyObject *arg)
{
    if (HRTFSpatter_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static void HRTFSpatter_apply_azi(void *object, double value, const asig_stream *source)
{
    hrtf_error(asig_hrtf_set_azi(object, value, source));
}

static PyObject *HRTFSpatter_setAzimuth(HRTFSpatter *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->azi, HRTFSpatter_apply_azi, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *HRTFSpatter_get_azi(HRTFSpatter *self, void *closure)
{
    return Asig_GetParameter(&self->azi, self->dsp.azi);
}

static int HRTFSpatter_set_azi(HRTFSpatter *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete azi.");

        return -1;
    }

    PyObject *result = HRTFSpatter_setAzimuth(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void HRTFSpatter_apply_ele(void *object, double value, const asig_stream *source)
{
    hrtf_error(asig_hrtf_set_ele(object, value, source));
}

static PyObject *HRTFSpatter_setElevation(HRTFSpatter *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->ele, HRTFSpatter_apply_ele, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *HRTFSpatter_get_ele(HRTFSpatter *self, void *closure)
{
    return Asig_GetParameter(&self->ele, self->dsp.ele);
}

static int HRTFSpatter_set_ele(HRTFSpatter *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete ele.");

        return -1;
    }

    PyObject *result = HRTFSpatter_setElevation(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *HRTFSpatter_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *hrtfdata = NULL, *azi = NULL, *ele = NULL;
    /* Existing producer keyword order. */
    static char *keywords[] = {"input", "hrtfdata", "azi", "ele", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OOO", keywords, &input, &hrtfdata, &azi, &ele))
    {
        return NULL;
    }

    PyTypeObject *expected = PyoType_GetCurrent(PYO_RUNTIME_TYPE_HRTFDATA);
    if (!hrtfdata || !PyObject_TypeCheck(hrtfdata, expected))
    {
        PyErr_SetString(PyExc_TypeError, "Expected initialized HRTFData.");

        return NULL;
    }

    HRTFSpatter *self = (HRTFSpatter *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (hrtf_input(&self->input, input, asig_server_get_buffer_size(server)) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->hrtfdata = (HRTFData *)Py_NewRef(hrtfdata);
    if (hrtf_error(asig_hrtf_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        &self->hrtfdata->dsp,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(HRTFSpatter_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (azi)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAzimuth", azi);
    }

    if (ele)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setElevation", ele);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed producer properties. */
static PyGetSetDef HRTFSpatter_getset[] = {
    {"input", (getter)HRTFSpatter_get_input, (setter)HRTFSpatter_set_input, NULL, NULL},
    {"azi", (getter)HRTFSpatter_get_azi, (setter)HRTFSpatter_set_azi, NULL, NULL},
    {"ele", (getter)HRTFSpatter_get_ele, (setter)HRTFSpatter_set_ele, NULL, NULL},
    {NULL}
};

/* Immutable provider identities. */
static PyMemberDef HRTFSpatter_members[] = {
    {"server", T_OBJECT_EX, offsetof(HRTFSpatter, server), READONLY, "server."},
    {"stream", T_OBJECT_EX, offsetof(HRTFSpatter, stream), READONLY, "stream."},
    {"hrtfdata", T_OBJECT_EX, offsetof(HRTFSpatter, hrtfdata), READONLY, "hrtfdata."},
    {NULL}
};

/* Producer connection, control and scheduling methods. */
static PyMethodDef HRTFSpatter_methods[] = {
    {"getServer", (PyCFunction)HRTFSpatter_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)HRTFSpatter_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)HRTFSpatter_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)HRTFSpatter_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setInput", (PyCFunction)HRTFSpatter_setInput, METH_O, "setInput."},
    {"setAzimuth", (PyCFunction)HRTFSpatter_setAzimuth, METH_O, "setAzimuth."},
    {"setElevation", (PyCFunction)HRTFSpatter_setElevation, METH_O, "setElevation."},
    {NULL}
};

/* Python producer lifecycle, methods and constructor. */
static PyType_Slot HRTFSpatterType_slots[] = {
    {Py_tp_doc, "HRTFSpatter stereo producer."},
    {Py_tp_dealloc, HRTFSpatter_dealloc},
    {Py_tp_traverse, HRTFSpatter_traverse},
    {Py_tp_clear, HRTFSpatter_clear},
    {Py_tp_getset, HRTFSpatter_getset},
    {Py_tp_members, HRTFSpatter_members},
    {Py_tp_methods, HRTFSpatter_methods},
    {Py_tp_new, HRTFSpatter_new},
    {0, NULL}
};

/* Python producer type definition. */
static PyType_Spec HRTFSpatterType_spec = {
    "_pyo.HRTFSpatter_base", sizeof(HRTFSpatter), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, HRTFSpatterType_slots
};

PyTypeObject *PyoCreateHRTFSpatterType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &HRTFSpatterType_spec, NULL);
}

/* Python provider owners and concrete native stereo producer. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter input;
    AsigParameter azi;
    AsigParameter ele;
    AsigParameter azispan;
    AsigParameter elespan;
    asig_binaural dsp;
} Binauraler;

static void Binauraler_compute(Binauraler *self)
{
    asig_binaural_process(&self->dsp);
}

static int Binauraler_traverse(Binauraler *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);

    Py_VISIT(self->azi.object);
    Py_VISIT(self->azi.stream);
    Py_VISIT(self->ele.object);
    Py_VISIT(self->ele.stream);
    Py_VISIT(self->azispan.object);
    Py_VISIT(self->azispan.stream);
    Py_VISIT(self->elespan.object);
    Py_VISIT(self->elespan.stream);

    return 0;
}

static int Binauraler_clear(Binauraler *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_binaural_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->azi);
    Asig_ClearParameter(&self->ele);
    Asig_ClearParameter(&self->azispan);
    Asig_ClearParameter(&self->elespan);
    Py_CLEAR(self->server);

    return 0;
}

static void Binauraler_dealloc(Binauraler *self)
{
    pyo_GC_UNTRACK(self);
    Binauraler_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Binauraler_play(Binauraler *self, PyObject *args, PyObject *kwds)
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

static PyObject *Binauraler_stop(Binauraler *self, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static PyObject *Binauraler_getServer(Binauraler *self)
{
    GET_SERVER
}

static PyObject *Binauraler_getStream(Binauraler *self)
{
    GET_STREAM
}

static PyObject *Binauraler_get_input(Binauraler *self, void *closure)
{
    return Py_NewRef(self->input.object);
}

static int Binauraler_set_input(Binauraler *self, PyObject *value, void *closure)
{
    AsigParameter replacement = {0};
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete input.");

        return -1;
    }

    if (hrtf_input(&replacement, value, self->dsp.base.bufsize) < 0)
    {
        return -1;
    }

    if (hrtf_error(asig_binaural_set_input(&self->dsp, replacement.stream->core)) < 0)
    {
        Asig_ClearParameter(&replacement);

        return -1;
    }

    Asig_ClearParameter(&self->input);
    self->input = replacement;

    return 0;
}

static PyObject *Binauraler_setInput(Binauraler *self, PyObject *arg)
{
    if (Binauraler_set_input(self, arg, NULL) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static void Binauraler_apply_azi(void *object, double value, const asig_stream *source)
{
    hrtf_error(asig_binaural_set_azi(object, value, source));
}

static PyObject *Binauraler_setAzimuth(Binauraler *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->azi, Binauraler_apply_azi, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Binauraler_get_azi(Binauraler *self, void *closure)
{
    return Asig_GetParameter(&self->azi, self->dsp.azi);
}

static int Binauraler_set_azi(Binauraler *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete azi.");

        return -1;
    }

    PyObject *result = Binauraler_setAzimuth(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Binauraler_apply_ele(void *object, double value, const asig_stream *source)
{
    hrtf_error(asig_binaural_set_ele(object, value, source));
}

static PyObject *Binauraler_setElevation(Binauraler *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->ele, Binauraler_apply_ele, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Binauraler_get_ele(Binauraler *self, void *closure)
{
    return Asig_GetParameter(&self->ele, self->dsp.ele);
}

static int Binauraler_set_ele(Binauraler *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete ele.");

        return -1;
    }

    PyObject *result = Binauraler_setElevation(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Binauraler_apply_azispan(void *object, double value, const asig_stream *source)
{
    hrtf_error(asig_binaural_set_azispan(object, value, source));
}

static PyObject *Binauraler_setAzispan(Binauraler *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->azispan, Binauraler_apply_azispan, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Binauraler_get_azispan(Binauraler *self, void *closure)
{
    return Asig_GetParameter(&self->azispan, self->dsp.azispan);
}

static int Binauraler_set_azispan(Binauraler *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete azispan.");

        return -1;
    }

    PyObject *result = Binauraler_setAzispan(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Binauraler_apply_elespan(void *object, double value, const asig_stream *source)
{
    hrtf_error(asig_binaural_set_elespan(object, value, source));
}

static PyObject *Binauraler_setElespan(Binauraler *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->elespan, Binauraler_apply_elespan, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Binauraler_get_elespan(Binauraler *self, void *closure)
{
    return Asig_GetParameter(&self->elespan, self->dsp.elespan);
}

static int Binauraler_set_elespan(Binauraler *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete elespan.");

        return -1;
    }

    PyObject *result = Binauraler_setElespan(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Binauraler_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *azi = NULL, *ele = NULL, *azispan = NULL, *elespan = NULL;
    /* Existing producer keyword order. */
    static char *keywords[] = {"input", "azi", "ele", "azispan", "elespan", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OOOO", keywords, &input, &azi, &ele, &azispan, &elespan))
    {
        return NULL;
    }

    Binauraler *self = (Binauraler *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (hrtf_input(&self->input, input, asig_server_get_buffer_size(server)) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    if (hrtf_error(asig_binaural_init_from_server(&self->dsp, server, self->input.stream->core, NULL)) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Binauraler_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (azi)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAzimuth", azi);
    }

    if (ele)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setElevation", ele);
    }

    if (azispan)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAzispan", azispan);
    }

    if (elespan)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setElespan", elespan);
    }

    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed producer properties. */
static PyGetSetDef Binauraler_getset[] = {
    {"input", (getter)Binauraler_get_input, (setter)Binauraler_set_input, NULL, NULL},
    {"azi", (getter)Binauraler_get_azi, (setter)Binauraler_set_azi, NULL, NULL},
    {"ele", (getter)Binauraler_get_ele, (setter)Binauraler_set_ele, NULL, NULL},
    {"azispan", (getter)Binauraler_get_azispan, (setter)Binauraler_set_azispan, NULL, NULL},
    {"elespan", (getter)Binauraler_get_elespan, (setter)Binauraler_set_elespan, NULL, NULL},
    {NULL}
};

/* Immutable provider identities. */
static PyMemberDef Binauraler_members[] = {
    {"server", T_OBJECT_EX, offsetof(Binauraler, server), READONLY, "server."},
    {"stream", T_OBJECT_EX, offsetof(Binauraler, stream), READONLY, "stream."},
    {NULL}
};

/* Producer connection, control and scheduling methods. */
static PyMethodDef Binauraler_methods[] = {
    {"getServer", (PyCFunction)Binauraler_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)Binauraler_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)Binauraler_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)Binauraler_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"setInput", (PyCFunction)Binauraler_setInput, METH_O, "setInput."},
    {"setAzimuth", (PyCFunction)Binauraler_setAzimuth, METH_O, "setAzimuth."},
    {"setElevation", (PyCFunction)Binauraler_setElevation, METH_O, "setElevation."},
    {"setAzispan", (PyCFunction)Binauraler_setAzispan, METH_O, "setAzispan."},
    {"setElespan", (PyCFunction)Binauraler_setElespan, METH_O, "setElespan."},
    {NULL}
};

/* Python producer lifecycle, methods and constructor. */
static PyType_Slot BinauralerType_slots[] = {
    {Py_tp_doc, "Binauraler stereo producer."},
    {Py_tp_dealloc, Binauraler_dealloc},
    {Py_tp_traverse, Binauraler_traverse},
    {Py_tp_clear, Binauraler_clear},
    {Py_tp_getset, Binauraler_getset},
    {Py_tp_members, Binauraler_members},
    {Py_tp_methods, Binauraler_methods},
    {Py_tp_new, Binauraler_new},
    {0, NULL}
};

/* Python producer type definition. */
static PyType_Spec BinauralerType_spec = {
    "_pyo.Binauraler_base", sizeof(Binauraler), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, BinauralerType_slots
};

PyTypeObject *PyoCreateBinauralerType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &BinauralerType_spec, NULL);
}

/* Independently scheduled component view retaining its native producer owner. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_output dsp;
} SpatialOutput;

static void SpatialOutput_compute(SpatialOutput *self)
{
    asig_output_process(&self->dsp);
}

static int SpatialOutput_traverse(SpatialOutput *self, visitproc visit, void *arg)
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

static int SpatialOutput_clear(SpatialOutput *self)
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

static void SpatialOutput_dealloc(SpatialOutput *self)
{
    pyo_GC_UNTRACK(self);
    SpatialOutput_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *SpatialOutput_getServer(SpatialOutput *self)
{
    GET_SERVER
}

static PyObject *SpatialOutput_getStream(SpatialOutput *self)
{
    GET_STREAM
}

static PyObject *SpatialOutput_play(SpatialOutput *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *SpatialOutput_stop(SpatialOutput *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *SpatialOutput_setMul(SpatialOutput *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *SpatialOutput_setAdd(SpatialOutput *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SpatialOutput_setDiv(SpatialOutput *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *SpatialOutput_setSub(SpatialOutput *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SpatialOutput_multiply(SpatialOutput *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *SpatialOutput_add(SpatialOutput *self, PyObject *arg)
{
    ADD
}

static PyObject *SpatialOutput_sub(SpatialOutput *self, PyObject *arg)
{
    SUB
}

static PyObject *SpatialOutput_div(SpatialOutput *self, PyObject *arg)
{
    DIV
}

static PyObject *SpatialOutput_inplace_multiply(SpatialOutput *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *SpatialOutput_inplace_add(SpatialOutput *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *SpatialOutput_inplace_sub(SpatialOutput *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *SpatialOutput_inplace_div(SpatialOutput *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *SpatialOutput_get_mul(SpatialOutput *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int SpatialOutput_set_mul(SpatialOutput *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = SpatialOutput_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SpatialOutput_get_add(SpatialOutput *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int SpatialOutput_set_add(SpatialOutput *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = SpatialOutput_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SpatialOutput_out(SpatialOutput *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *SpatialOutput_new_kind(PyTypeObject *type, PyObject *args, PyObject *kwds, int kind)
{
    PyObject *producer, *mul = NULL, *add = NULL;
    int channel;
    /* Existing component-view constructor keyword order. */
    static char *keywords[] = {"mainSplitter", "chnl", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "Oi|OO", keywords, &producer, &channel, &mul, &add))
    {
        return NULL;
    }

    PyTypeObject *expected = PyoType_GetCurrent(kind == 0 ? PYO_RUNTIME_TYPE_HRTFSPATTER : PYO_RUNTIME_TYPE_BINAURALER);
    if (!PyObject_TypeCheck(producer, expected))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a matching spatial producer.");

        return NULL;
    }

    asig_multi_output *base = kind == 0 ? &((HRTFSpatter *)producer)->dsp.base :
        &((Binauraler *)producer)->dsp.base;
    const asig_stream *source = asig_multi_output_get_output(base, (size_t)channel);
    if (!source)
    {
        PyErr_SetString(PyExc_ValueError, "Stereo component must be 0 (left) or 1 (right).");

        return NULL;
    }

    SpatialOutput *self = (SpatialOutput *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    self->producer = Py_NewRef(producer);
    INIT_OBJECT_COMMON_DSP
    if (hrtf_error(asig_output_init(
        &self->dsp,
        base->sr,
        base->bufsize,
        source,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(SpatialOutput_compute));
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

static PyObject *HRTF_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    return SpatialOutput_new_kind(type, args, kwds, 0);
}

/* Native-backed properties and immutable binding identities for HRTF. */
static PyGetSetDef HRTF_getset[] = {
    {"mul", (getter)SpatialOutput_get_mul, (setter)SpatialOutput_set_mul, NULL, NULL},
    {"add", (getter)SpatialOutput_get_add, (setter)SpatialOutput_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for HRTF. */
static PyMemberDef HRTF_members[] = {
    {"server", T_OBJECT_EX, offsetof(SpatialOutput, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(SpatialOutput, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for HRTF. */
static PyMethodDef HRTF_methods[] = {
    {"getServer", (PyCFunction)SpatialOutput_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)SpatialOutput_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)SpatialOutput_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)SpatialOutput_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)SpatialOutput_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)SpatialOutput_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)SpatialOutput_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)SpatialOutput_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)SpatialOutput_setSub, METH_O, "setSub."},
    {NULL}
};

/* Python heap type slots for HRTF. */
static PyType_Slot HRTFType_slots[] = {
    {Py_tp_dealloc, SpatialOutput_dealloc},
    {Py_tp_traverse, SpatialOutput_traverse},
    {Py_tp_clear, SpatialOutput_clear},
    {Py_tp_methods, HRTF_methods},
    {Py_tp_members, HRTF_members},
    {Py_tp_getset, HRTF_getset},
    {Py_tp_new, HRTF_new},
    {Py_nb_multiply, SpatialOutput_multiply},
    {Py_nb_add, SpatialOutput_add},
    {Py_nb_subtract, SpatialOutput_sub},
    {Py_nb_true_divide, SpatialOutput_div},
    {Py_nb_inplace_multiply, SpatialOutput_inplace_multiply},
    {Py_nb_inplace_add, SpatialOutput_inplace_add},
    {Py_nb_inplace_subtract, SpatialOutput_inplace_sub},
    {Py_nb_inplace_true_divide, SpatialOutput_inplace_div},
    {0, NULL}
};

/* Python heap type specification for HRTF. */
static PyType_Spec HRTFType_spec = {
    "_pyo.HRTF_base", sizeof(SpatialOutput), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, HRTFType_slots
};

PyTypeObject *PyoCreateHRTFType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &HRTFType_spec, NULL);
}

static PyObject *Binaural_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    return SpatialOutput_new_kind(type, args, kwds, 1);
}

/* Native-backed properties and immutable binding identities for Binaural. */
static PyGetSetDef Binaural_getset[] = {
    {"mul", (getter)SpatialOutput_get_mul, (setter)SpatialOutput_set_mul, NULL, NULL},
    {"add", (getter)SpatialOutput_get_add, (setter)SpatialOutput_set_add, NULL, NULL},
    {NULL}
};

/* Read-only server and stream references for Binaural. */
static PyMemberDef Binaural_members[] = {
    {"server", T_OBJECT_EX, offsetof(SpatialOutput, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(SpatialOutput, stream), READONLY, "Stream."},
    {NULL}
};

/* Public adapter methods for Binaural. */
static PyMethodDef Binaural_methods[] = {
    {"getServer", (PyCFunction)SpatialOutput_getServer, METH_NOARGS, "getServer."},
    {"_getStream", (PyCFunction)SpatialOutput_getStream, METH_NOARGS, "_getStream."},
    {"play", (PyCFunction)SpatialOutput_play, METH_VARARGS | METH_KEYWORDS, "play."},
    {"stop", (PyCFunction)SpatialOutput_stop, METH_VARARGS | METH_KEYWORDS, "stop."},
    {"out", (PyCFunction)SpatialOutput_out, METH_VARARGS | METH_KEYWORDS, "out."},
    {"setMul", (PyCFunction)SpatialOutput_setMul, METH_O, "setMul."},
    {"setAdd", (PyCFunction)SpatialOutput_setAdd, METH_O, "setAdd."},
    {"setDiv", (PyCFunction)SpatialOutput_setDiv, METH_O, "setDiv."},
    {"setSub", (PyCFunction)SpatialOutput_setSub, METH_O, "setSub."},
    {NULL}
};

/* Python heap type slots for Binaural. */
static PyType_Slot BinauralType_slots[] = {
    {Py_tp_dealloc, SpatialOutput_dealloc},
    {Py_tp_traverse, SpatialOutput_traverse},
    {Py_tp_clear, SpatialOutput_clear},
    {Py_tp_methods, Binaural_methods},
    {Py_tp_members, Binaural_members},
    {Py_tp_getset, Binaural_getset},
    {Py_tp_new, Binaural_new},
    {Py_nb_multiply, SpatialOutput_multiply},
    {Py_nb_add, SpatialOutput_add},
    {Py_nb_subtract, SpatialOutput_sub},
    {Py_nb_true_divide, SpatialOutput_div},
    {Py_nb_inplace_multiply, SpatialOutput_inplace_multiply},
    {Py_nb_inplace_add, SpatialOutput_inplace_add},
    {Py_nb_inplace_subtract, SpatialOutput_inplace_sub},
    {Py_nb_inplace_true_divide, SpatialOutput_inplace_div},
    {0, NULL}
};

/* Python heap type specification for Binaural. */
static PyType_Spec BinauralType_spec = {
    "_pyo.Binaural_base", sizeof(SpatialOutput), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, BinauralType_slots
};

PyTypeObject *PyoCreateBinauralType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &BinauralType_spec, NULL);
}
