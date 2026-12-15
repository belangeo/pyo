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

#include "asigmodule.h"
#include "pyomodule.h"
#include "streammodule.h"
#include "servermodule.h"
#include "dummymodule.h"
#include "structmember.h"
#include "soundfile.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Translate native preparation failures before committing Python references. */
static int record_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError,"Invalid recording/playback configuration or source connection.");
    }

    return -1;
}

/* Snapshot list membership before conversions may reenter Python. */
static asig_sample *record_values(PyObject *arg, size_t *count)
{
    if (!PyList_Check(arg))
    {
        PyErr_SetString(PyExc_TypeError,"Playback values must be a list.");
        return NULL;
    }

    PyObject *snapshot = PyList_AsTuple(arg);
    if (!snapshot)
    {
        return NULL;
    }

    Py_ssize_t size = PyTuple_GET_SIZE(snapshot);
    if (!size || (size_t)size > SIZE_MAX/sizeof(asig_sample))
    {
        Py_DECREF(snapshot);
        PyErr_SetString(PyExc_ValueError,"Invalid playback value count.");
        return NULL;
    }

    asig_sample *values = PyMem_Malloc((size_t)size*sizeof(*values));
    if (!values)
    {
        Py_DECREF(snapshot);
        PyErr_NoMemory();
        return NULL;
    }

    for (Py_ssize_t i = 0; i < size; i++)
    {
        values[i] = (asig_sample)PyFloat_AsDouble(PyTuple_GET_ITEM(snapshot,i));
        if (PyErr_Occurred())
        {
            PyMem_Free(values);
            Py_DECREF(snapshot);
            return NULL;
        }
    }

    Py_DECREF(snapshot);
    *count = (size_t)size;

    return values;
}

/* Convert seconds to checked signed sample offsets without assuming the platform's long width. */
static int64_t *record_timestamps(PyObject *arg, double sample_rate, size_t *count)
{
    if (!PyList_Check(arg))
    {
        PyErr_SetString(PyExc_TypeError,"Playback timestamps must be a list.");
        return NULL;
    }

    PyObject *snapshot = PyList_AsTuple(arg);
    if (!snapshot)
    {
        return NULL;
    }

    Py_ssize_t size = PyTuple_GET_SIZE(snapshot);
    if (!size || (size_t)size > SIZE_MAX/sizeof(int64_t))
    {
        Py_DECREF(snapshot);
        PyErr_SetString(PyExc_ValueError,"Invalid timestamp count.");
        return NULL;
    }

    int64_t *timestamps = PyMem_Malloc((size_t)size*sizeof(*timestamps));
    if (!timestamps)
    {
        Py_DECREF(snapshot);
        PyErr_NoMemory();
        return NULL;
    }

    for (Py_ssize_t i = 0; i < size; i++)
    {
        double seconds = PyFloat_AsDouble(PyTuple_GET_ITEM(snapshot,i));
        if (PyErr_Occurred())
        {
            goto error;
        }

        PyObject *sample = PyLong_FromDouble(seconds*sample_rate);
        if (!sample)
        {
            goto error;
        }

        timestamps[i] = PyLong_AsLongLong(sample);
        Py_DECREF(sample);
        if (PyErr_Occurred())
        {
            goto error;
        }
    }

    Py_DECREF(snapshot);
    *count = (size_t)size;
    return timestamps;
error:
    Py_DECREF(snapshot);
    PyMem_Free(timestamps);

    return NULL;
}

static int record_inputs(
    PyObject *input,
    int frames,
    PyObject **owners,
    PyObject **streams,
    const asig_stream ***descriptors
)
{
    if (!PyList_Check(input))
    {
        PyErr_SetString(PyExc_TypeError, "Record input must be a list of audio providers.");

        return -1;
    }

    Py_ssize_t count = PyList_GET_SIZE(input);
    if (count > INT_MAX || (size_t)count > SIZE_MAX / sizeof(asig_stream *))
    {
        PyErr_SetString(PyExc_ValueError, "Too many Record inputs.");

        return -1;
    }

    *owners = PyList_AsTuple(input);
    *streams = PyTuple_New(count);
    *descriptors = count ? PyMem_Malloc((size_t)count * sizeof(**descriptors)) : NULL;
    if (!*owners || !*streams || (count && !*descriptors))
    {
        Py_CLEAR(*owners);
        Py_CLEAR(*streams);
        PyMem_Free(*descriptors);
        *descriptors = NULL;
        PyErr_NoMemory();

        return -1;
    }

    for (Py_ssize_t i = 0; i < count; i++)
    {
        Stream *stream = Asig_GetStream(PyTuple_GET_ITEM(*owners, i), frames);
        if (!stream)
        {
            Py_CLEAR(*owners);
            Py_CLEAR(*streams);
            PyMem_Free(*descriptors);
            *descriptors = NULL;

            return -1;
        }

        PyTuple_SET_ITEM(*streams, i, (PyObject *)stream);
        (*descriptors)[i] = stream->core;
    }

    return 0;
}

/* Python owners and concrete native Record state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    PyObject *input_owners;
    PyObject *input_streams;
    asig_soundfile recfile;
    int io_failed;
    asig_record dsp;
} Record;

static void Record_compute(Record *self)
{
    asig_record_process(&self->dsp);
    size_t items = 0;
    const asig_sample *chunk = asig_record_get_chunk(&self->dsp, &items);
    if (chunk)
    {
        size_t frames = items / (size_t)self->dsp.channels;
        size_t written = 0;
#ifdef USE_DOUBLE
        asig_status status = asig_soundfile_write_double(&self->recfile, chunk, frames, &written);
#else
        asig_status status = asig_soundfile_write_float(&self->recfile, chunk, frames, &written);
#endif // USE_DOUBLE
        if (status != ASIG_OK || written != frames)
        {
            self->io_failed = 1;
            asig_stream_stop(&self->dsp.base.stream);
        }
    }
}

static int Record_traverse(Record *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_owners);
    Py_VISIT(self->input_streams);

    return 0;
}

static int Record_clear(Record *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_soundfile_close(&self->recfile);

    asig_record_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input);
    Py_CLEAR(self->input_owners);
    Py_CLEAR(self->input_streams);
    Py_CLEAR(self->server);

    return 0;
}

static void Record_dealloc(Record *self)
{
    pyo_GC_UNTRACK(self);
    Record_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Record_getServer(Record *self)
{
    GET_SERVER
}

static PyObject *Record_getStream(Record *self)
{
    GET_STREAM
}

static PyObject *Record_play(Record *self, PyObject *args, PyObject *kwds)
{
    if (!self->recfile.handle || self->io_failed)
    {
        PyErr_SetString(PyExc_OSError,"Recording file is closed or failed.");
        return NULL;
    }

    PyObject *result = Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);

    return result;
}

static PyObject *Record_stop(Record *self, PyObject *args, PyObject *kwds)
{
    float wait = 0;
    /* Existing stop scheduling keyword. */
    static char *keywords[] = {"wait",NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"|f",keywords,&wait))
    {
        return NULL;
    }

    PyObject *result = Asig_Stop(&self->dsp.base,args,kwds);
    if (!result)
    {
        return NULL;
    }

    if (wait == 0)
    {
        asig_status status = asig_soundfile_close(&self->recfile);
        if (status != ASIG_OK || self->io_failed)
        {
            Py_DECREF(result);
            PyErr_SetString(PyExc_OSError,"Soundfile writing or finalization failed.");
            return NULL;
        }
    }

    return result;
}

static PyObject *Record_setInput(Record *self, PyObject *arg)
{
    PyObject *owners = NULL, *streams = NULL;
    const asig_stream **descriptors = NULL;
    if (record_inputs(arg, self->dsp.base.bufsize, &owners, &streams, &descriptors) < 0)
    {
        return NULL;
    }

    asig_status status = asig_record_set_inputs(&self->dsp, descriptors, (size_t)PyTuple_GET_SIZE(owners));
    PyMem_Free(descriptors);
    if (record_error(status) < 0)
    {
        Py_DECREF(owners);
        Py_DECREF(streams);

        return NULL;
    }

    PyObject *previous_input = self->input;
    PyObject *previous_owners = self->input_owners;
    PyObject *previous_streams = self->input_streams;
    self->input = Py_NewRef(arg);
    self->input_owners = owners;
    self->input_streams = streams;
    Py_XDECREF(previous_streams);
    Py_XDECREF(previous_owners);
    Py_XDECREF(previous_input);
    Py_RETURN_NONE;
}

static PyObject *Record_get_input(Record *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->input);
}

static int Record_set_input(Record *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete Record input connections.");

        return -1;
    }

    PyObject *result = Record_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Record_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    const char *filename;
    Py_ssize_t path_size;
    int channels=2, fileformat=0, sampletype=0, buffering=4;
    double quality=.4;
    /* Public constructor keyword order. */
    static char *keywords[] = {"input","filename","chnls","fileformat","sampletype","buffering","quality",NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "Os#|iiiid",
        keywords,
        &input,
        &filename,
        &path_size,
        &channels,
        &fileformat,
        &sampletype,
        &buffering,
        &quality
    ))
    {
        return NULL;
    }

    Record *self = (Record *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    const asig_stream **inputs = NULL;
    if (record_inputs(input,frames,&self->input_owners,&self->input_streams,&inputs) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_record_init_from_server(
        &self->dsp,
        server,
        channels,
        buffering,
        inputs,
        (size_t)PyTuple_GET_SIZE(self->input_owners),
        NULL
    );
    PyMem_Free(inputs);
    if (record_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (fileformat < 0 ||
        fileformat > 7 ||
        sampletype < 0 ||
        sampletype > 6 ||
        !isfinite(quality) ||
        quality < 0 ||
        quality > 1 ||
        (size_t)path_size != strlen(filename))
    {
        PyErr_SetString(PyExc_ValueError,"Invalid recording file format, quality or path.");
        Py_DECREF(self);
        return NULL;
    }

    asig_soundfile_info info = {0};
    if (self->dsp.base.sr > INT_MAX)
    {
        PyErr_SetString(PyExc_ValueError,"Recording sample rate exceeds the file format range.");
        Py_DECREF(self);
        return NULL;
    }

    info.sample_rate = (int)self->dsp.base.sr;
    info.channels = channels;
    /* Existing format and sample-encoding selections. */
    static const int formats[] = {
        ASIG_FORMAT_WAV,
        ASIG_FORMAT_AIFF,
        ASIG_FORMAT_AU,
        ASIG_FORMAT_RAW,
        ASIG_FORMAT_SD2,
        ASIG_FORMAT_FLAC,
        ASIG_FORMAT_CAF,
        ASIG_FORMAT_OGG|ASIG_FORMAT_VORBIS,
    };
    /* Sample encodings for uncompressed recording formats. */
    static const int encodings[] = {
        ASIG_FORMAT_PCM_16,
        ASIG_FORMAT_PCM_24,
        ASIG_FORMAT_PCM_32,
        ASIG_FORMAT_FLOAT,
        ASIG_FORMAT_DOUBLE,
        ASIG_FORMAT_ULAW,
        ASIG_FORMAT_ALAW,
    };
    info.format = formats[fileformat] | (fileformat == 7 ? 0 : encodings[sampletype]);
    asig_status file_status = asig_soundfile_open(&self->recfile, filename, ASIG_SOUNDFILE_WRITE, &info, NULL);
    if (file_status != ASIG_OK)
    {
        PyErr_SetString(PyExc_OSError,asig_soundfile_error(&self->recfile));
        Py_DECREF(self);
        return NULL;
    }

    if (fileformat == 5 || fileformat == 7)
    {
        file_status = asig_soundfile_set_quality(&self->recfile, quality);
        if (file_status != ASIG_OK)
        {
            PyErr_SetString(PyExc_OSError, asig_soundfile_error(&self->recfile));
            Py_DECREF(self);
            return NULL;
        }
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(Record_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed control properties. */
static PyGetSetDef Record_getset[] = {
    {"input",(getter)Record_get_input,(setter)Record_set_input,NULL,NULL},
    {NULL}
};

/* Immutable stream identities. */
static PyMemberDef Record_members[] = {
    {"server",T_OBJECT_EX,offsetof(Record,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(Record,stream),READONLY,"stream."},
    {NULL}
};

/* Public scheduling, control and data-access methods. */
static PyMethodDef Record_methods[] = {
    {"getServer",(PyCFunction)Record_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)Record_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)Record_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)Record_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"setInput",(PyCFunction)Record_setInput,METH_O,"setInput."},
    {NULL}
};

/* Runtime-specific heap type definition. */
static PyType_Slot RecordType_slots[] = {
    {Py_tp_dealloc,Record_dealloc},
    {Py_tp_traverse,Record_traverse},
    {Py_tp_clear,Record_clear},
    {Py_tp_methods,Record_methods},
    {Py_tp_members,Record_members},
    {Py_tp_getset,Record_getset},
    {Py_tp_new,Record_new},
    {Py_tp_doc,"Record native recording/playback adapter."},
    {0,NULL}
};

/* Public name and GC ownership flags. */
static PyType_Spec RecordType_spec = {
    "_pyo.Record_base",
    sizeof(Record),
    0,
    Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE|Py_TPFLAGS_HAVE_GC,
    RecordType_slots,
};

PyTypeObject *PyoCreateRecordType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&RecordType_spec,NULL);
}

/* Python owners and concrete native ControlRec state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    asig_control_rec dsp;
} ControlRec;

static void ControlRec_compute(ControlRec *self)
{
    asig_status status = asig_control_rec_prepare(&self->dsp);
    if (status != ASIG_OK)
    {
        asig_stream_stop(&self->dsp.base.stream);
        record_error(status);
        PyErr_WriteUnraisable((PyObject *)self);
        return;
    }

    asig_control_rec_process(&self->dsp);
}

static int ControlRec_traverse(ControlRec *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int ControlRec_clear(ControlRec *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_control_rec_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void ControlRec_dealloc(ControlRec *self)
{
    pyo_GC_UNTRACK(self);
    ControlRec_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *ControlRec_getServer(ControlRec *self)
{
    GET_SERVER
}

static PyObject *ControlRec_getStream(ControlRec *self)
{
    GET_STREAM
}

static PyObject *ControlRec_play(ControlRec *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
    if (result)
    {
        asig_control_rec_reset(&self->dsp);
    }

    return result;
}

static PyObject *ControlRec_stop(ControlRec *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Stop(&self->dsp.base,args,kwds);

    return result;
}

static PyObject *ControlRec_getData(ControlRec *self)
{
    if (!self->dsp.size && self->dsp.base.stream.active)
    {
        asig_stream_stop(&self->dsp.base.stream);
    }

    size_t count = self->dsp.size ? self->dsp.size : self->dsp.count;
    if (count > PY_SSIZE_T_MAX)
    {
        return PyErr_NoMemory();
    }

    PyObject *data = PyList_New((Py_ssize_t)count);
    if (!data)
    {
        return NULL;
    }

    asig_sample scale = 1.0/self->dsp.rate;
    for (size_t i = 0; i < count; i++)
    {
        asig_sample time = i*scale;
        PyObject *point = Py_BuildValue("(dd)",(double)time,(double)self->dsp.buffer[i]);
        if (!point)
        {
            Py_DECREF(data);
            return NULL;
        }

        PyList_SET_ITEM(data,(Py_ssize_t)i,point);
    }

    return data;
}

static void ControlRec_apply_input(void *object, double value, const asig_stream *source)
{
    ControlRec *self = object;
    (void)value;
    record_error(asig_control_rec_set_input(&self->dsp,source));
}

static PyObject *ControlRec_setInput(ControlRec *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->input,ControlRec_apply_input,self,self->dsp.base.bufsize);
}

static PyObject *ControlRec_get_input(ControlRec *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input,0);
}

static int ControlRec_set_input(ControlRec *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete recording sources.");
        return -1;
    }

    PyObject *result = ControlRec_setInput(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *ControlRec_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    int rate=1000;
    double duration=0;
    /* Public constructor keyword order. */
    static char *keywords[] = {"input","rate","dur",NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"O|id",keywords,&input,&rate,&duration))
    {
        return NULL;
    }

    ControlRec *self = (ControlRec *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    self->input.stream = Asig_GetStream(input,frames);
    if (!self->input.stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input.object = Py_NewRef(input);
    if (record_error(asig_control_rec_init_from_server(
        &self->dsp,
        server,
        self->input.stream->core,
        rate,
        duration,
        NULL
    )) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(ControlRec_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed control properties. */
static PyGetSetDef ControlRec_getset[] = {
    {"input",(getter)ControlRec_get_input,(setter)ControlRec_set_input,NULL,NULL},
    {NULL}
};

/* Immutable stream identities. */
static PyMemberDef ControlRec_members[] = {
    {"server",T_OBJECT_EX,offsetof(ControlRec,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(ControlRec,stream),READONLY,"stream."},
    {NULL}
};

/* Public scheduling, control and data-access methods. */
static PyMethodDef ControlRec_methods[] = {
    {"getServer",(PyCFunction)ControlRec_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)ControlRec_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)ControlRec_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)ControlRec_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"getData",(PyCFunction)ControlRec_getData,METH_NOARGS,"getData."},
    {"setInput",(PyCFunction)ControlRec_setInput,METH_O,"setInput."},
    {NULL}
};

/* Runtime-specific heap type definition. */
static PyType_Slot ControlRecType_slots[] = {
    {Py_tp_dealloc,ControlRec_dealloc},
    {Py_tp_traverse,ControlRec_traverse},
    {Py_tp_clear,ControlRec_clear},
    {Py_tp_methods,ControlRec_methods},
    {Py_tp_members,ControlRec_members},
    {Py_tp_getset,ControlRec_getset},
    {Py_tp_new,ControlRec_new},
    {Py_tp_doc,"ControlRec native recording/playback adapter."},
    {0,NULL}
};

/* Public name and GC ownership flags. */
static PyType_Spec ControlRecType_spec = {
    "_pyo.ControlRec_base",
    sizeof(ControlRec),
    0,
    Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE|Py_TPFLAGS_HAVE_GC,
    ControlRecType_slots,
};

PyTypeObject *PyoCreateControlRecType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&ControlRecType_spec,NULL);
}

/* Python owners and concrete native ControlRead state. */
typedef struct
{
    asig_audio_HEAD
    TriggerStream *trig_stream;
    asig_control_read dsp;
} ControlRead;

static void ControlRead_compute(ControlRead *self)
{
    asig_control_read_process(&self->dsp);
}

static int ControlRead_traverse(ControlRead *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->trig_stream);

    return 0;
}

static int ControlRead_clear(ControlRead *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    if (self->trig_stream)
    {
        self->trig_stream->data = NULL;
        Py_CLEAR(self->trig_stream->owner);
        Py_CLEAR(self->trig_stream);
    }

    asig_control_read_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void ControlRead_dealloc(ControlRead *self)
{
    pyo_GC_UNTRACK(self);
    ControlRead_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *ControlRead_getServer(ControlRead *self)
{
    GET_SERVER
}

static PyObject *ControlRead_getStream(ControlRead *self)
{
    GET_STREAM
}

static PyObject *ControlRead_play(ControlRead *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
    if (result)
    {
        asig_control_read_reset(&self->dsp);
    }

    return result;
}

static PyObject *ControlRead_stop(ControlRead *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Stop(&self->dsp.base,args,kwds);
    if (result)
    {
        self->dsp.go = 0;
    }

    return result;
}

static PyObject *ControlRead_setMul(ControlRead *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *ControlRead_setAdd(ControlRead *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *ControlRead_setDiv(ControlRead *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *ControlRead_setSub(ControlRead *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *ControlRead_multiply(ControlRead *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *ControlRead_add(ControlRead *self, PyObject *arg)
{
    ADD
}

static PyObject *ControlRead_sub(ControlRead *self, PyObject *arg)
{
    SUB
}

static PyObject *ControlRead_div(ControlRead *self, PyObject *arg)
{
    DIV
}

static PyObject *ControlRead_inplace_multiply(ControlRead *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *ControlRead_inplace_add(ControlRead *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *ControlRead_inplace_sub(ControlRead *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *ControlRead_inplace_div(ControlRead *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *ControlRead_get_mul(ControlRead *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int ControlRead_set_mul(ControlRead *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = ControlRead_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *ControlRead_get_add(ControlRead *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int ControlRead_set_add(ControlRead *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = ControlRead_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *ControlRead_getTriggerStream(ControlRead *self)
{
    if (!self->trig_stream || !self->trig_stream->data)
    {
        PyErr_SetString(PyExc_RuntimeError,"Detached completion stream.");
        return NULL;
    }

    if (!self->trig_stream->owner)
    {
        self->trig_stream->owner = Py_NewRef(self);
    }

    return Py_NewRef(self->trig_stream);
}

static PyObject *ControlRead_setValues(ControlRead *self, PyObject *arg)
{
    size_t count = 0;
    asig_sample *values = record_values(arg,&count);
    if (!values)
    {
        return NULL;
    }

    asig_status status = asig_control_read_set_values(&self->dsp,values,count);
    PyMem_Free(values);
    if (record_error(status) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *ControlRead_setLoop(ControlRead *self, PyObject *arg)
{
    long loop = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (loop < 0 || loop > 1 || record_error(asig_control_read_set_loop(&self->dsp,(int)loop)) < 0)
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_ValueError,"Loop must be zero or one.");
        }

        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *ControlRead_setRate(ControlRead *self, PyObject *arg)
{
    long rate = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (rate < 1 || rate > INT_MAX)
    {
        PyErr_SetString(PyExc_ValueError,"Invalid control rate.");
        return NULL;
    }

    if (record_error(asig_control_read_set_rate(&self->dsp,(int)rate)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *ControlRead_setInterp(ControlRead *self, PyObject *arg)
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

    if (record_error(asig_control_read_set_interp(&self->dsp,(int)mode)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *ControlRead_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *values, *mul=NULL, *add=NULL;
    int rate=1000, loop=0, interp=2;
    /* Public constructor keyword order. */
    static char *keywords[] = {"values","rate","loop","interp","mul","add",NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"O|iiiOO",keywords,&values,&rate,&loop,&interp,&mul,&add))
    {
        return NULL;
    }

    ControlRead *self = (ControlRead *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    (void)frames;
    size_t count = 0;
    asig_sample *copied = record_values(values,&count);
    if (!copied)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_status status = asig_control_read_init_from_server(&self->dsp,server,copied,count,rate,loop,interp,NULL);
    PyMem_Free(copied);
    if (record_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (mul)
    {
        PyObject *result = ControlRead_setMul(self,mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = ControlRead_setAdd(self,add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    self->trig_stream = (TriggerStream *)PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM)->tp_alloc(
        PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM),
        0
    );
    if (!self->trig_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->trig_stream->data = self->dsp.trigs_buffer;
    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(ControlRead_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed control properties. */
static PyGetSetDef ControlRead_getset[] = {
    {"mul",(getter)ControlRead_get_mul,(setter)ControlRead_set_mul,NULL,NULL},
    {"add",(getter)ControlRead_get_add,(setter)ControlRead_set_add,NULL,NULL},
    {NULL}
};

/* Immutable stream identities. */
static PyMemberDef ControlRead_members[] = {
    {"server",T_OBJECT_EX,offsetof(ControlRead,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(ControlRead,stream),READONLY,"stream."},
    {"trig_stream",T_OBJECT_EX,offsetof(ControlRead,trig_stream),READONLY,"trig_stream."},
    {NULL}
};

/* Public scheduling, control and data-access methods. */
static PyMethodDef ControlRead_methods[] = {
    {"getServer",(PyCFunction)ControlRead_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)ControlRead_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)ControlRead_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)ControlRead_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"setMul",(PyCFunction)ControlRead_setMul,METH_O,"setMul."},
    {"setAdd",(PyCFunction)ControlRead_setAdd,METH_O,"setAdd."},
    {"setSub",(PyCFunction)ControlRead_setSub,METH_O,"setSub."},
    {"setDiv",(PyCFunction)ControlRead_setDiv,METH_O,"setDiv."},
    {"_getTriggerStream",(PyCFunction)ControlRead_getTriggerStream,METH_NOARGS,"_getTriggerStream."},
    {"setValues",(PyCFunction)ControlRead_setValues,METH_O,"setValues."},
    {"setLoop",(PyCFunction)ControlRead_setLoop,METH_O,"setLoop."},
    {"setRate",(PyCFunction)ControlRead_setRate,METH_O,"setRate."},
    {"setInterp",(PyCFunction)ControlRead_setInterp,METH_O,"setInterp."},
    {NULL}
};

/* Runtime-specific heap type definition. */
static PyType_Slot ControlReadType_slots[] = {
    {Py_tp_dealloc,ControlRead_dealloc},
    {Py_tp_traverse,ControlRead_traverse},
    {Py_tp_clear,ControlRead_clear},
    {Py_tp_methods,ControlRead_methods},
    {Py_tp_members,ControlRead_members},
    {Py_tp_getset,ControlRead_getset},
    {Py_tp_new,ControlRead_new},
    {Py_tp_doc,"ControlRead native recording/playback adapter."},
    {Py_nb_add,ControlRead_add},
    {Py_nb_subtract,ControlRead_sub},
    {Py_nb_multiply,ControlRead_multiply},
    {Py_nb_true_divide,ControlRead_div},
    {Py_nb_inplace_add,ControlRead_inplace_add},
    {Py_nb_inplace_subtract,ControlRead_inplace_sub},
    {Py_nb_inplace_multiply,ControlRead_inplace_multiply},
    {Py_nb_inplace_true_divide,ControlRead_inplace_div},
    {0,NULL}
};

/* Public name and GC ownership flags. */
static PyType_Spec ControlReadType_spec = {
    "_pyo.ControlRead_base",
    sizeof(ControlRead),
    0,
    Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE|Py_TPFLAGS_HAVE_GC,
    ControlReadType_slots,
};

PyTypeObject *PyoCreateControlReadType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&ControlReadType_spec,NULL);
}

/* Python owners and concrete native NoteinRec state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter inputp;
    AsigParameter inputv;
    asig_notein_rec dsp;
} NoteinRec;

static void NoteinRec_compute(NoteinRec *self)
{
    asig_status status = asig_notein_rec_prepare(&self->dsp);
    if (status != ASIG_OK)
    {
        asig_stream_stop(&self->dsp.base.stream);
        record_error(status);
        PyErr_WriteUnraisable((PyObject *)self);
        return;
    }

    asig_notein_rec_process(&self->dsp);
}

static int NoteinRec_traverse(NoteinRec *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->inputp.object);
    Py_VISIT(self->inputp.stream);
    Py_VISIT(self->inputv.object);
    Py_VISIT(self->inputv.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int NoteinRec_clear(NoteinRec *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_notein_rec_destroy(&self->dsp);
    Asig_ClearParameter(&self->inputp);
    Asig_ClearParameter(&self->inputv);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void NoteinRec_dealloc(NoteinRec *self)
{
    pyo_GC_UNTRACK(self);
    NoteinRec_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *NoteinRec_getServer(NoteinRec *self)
{
    GET_SERVER
}

static PyObject *NoteinRec_getStream(NoteinRec *self)
{
    GET_STREAM
}

static PyObject *NoteinRec_play(NoteinRec *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
    if (result)
    {
        asig_notein_rec_reset(&self->dsp);
    }

    return result;
}

static PyObject *NoteinRec_stop(NoteinRec *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Stop(&self->dsp.base,args,kwds);

    return result;
}

static PyObject *NoteinRec_getData(NoteinRec *self)
{
    size_t count = self->dsp.count;
    if (count > PY_SSIZE_T_MAX)
    {
        return PyErr_NoMemory();
    }

    PyObject *data = PyList_New((Py_ssize_t)count);
    if (!data)
    {
        return NULL;
    }

    for (size_t i = 0; i < count; i++)
    {
        const asig_notein_event *event = &self->dsp.events[i];
        PyObject *point = Py_BuildValue("(ddd)",event->seconds,(double)event->pitch,(double)event->velocity);
        if (!point)
        {
            Py_DECREF(data);
            return NULL;
        }

        PyList_SET_ITEM(data,(Py_ssize_t)i,point);
    }

    return data;
}

static void NoteinRec_apply_inputp(void *object, double value, const asig_stream *source)
{
    NoteinRec *self = object;
    (void)value;
    record_error(asig_notein_rec_set_inputs(&self->dsp,source,self->dsp.velocity));
}

static PyObject *NoteinRec_setInputp(NoteinRec *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->inputp,NoteinRec_apply_inputp,self,self->dsp.base.bufsize);
}

static PyObject *NoteinRec_get_inputp(NoteinRec *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->inputp,0);
}

static int NoteinRec_set_inputp(NoteinRec *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete recording sources.");
        return -1;
    }

    PyObject *result = NoteinRec_setInputp(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void NoteinRec_apply_inputv(void *object, double value, const asig_stream *source)
{
    NoteinRec *self = object;
    (void)value;
    record_error(asig_notein_rec_set_inputs(&self->dsp,self->dsp.pitch,source));
}

static PyObject *NoteinRec_setInputv(NoteinRec *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->inputv,NoteinRec_apply_inputv,self,self->dsp.base.bufsize);
}

static PyObject *NoteinRec_get_inputv(NoteinRec *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->inputv,0);
}

static int NoteinRec_set_inputv(NoteinRec *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete recording sources.");
        return -1;
    }

    PyObject *result = NoteinRec_setInputv(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *NoteinRec_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *inputp, *inputv;
    /* Public constructor keyword order. */
    static char *keywords[] = {"inputp","inputv",NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"OO",keywords,&inputp,&inputv))
    {
        return NULL;
    }

    NoteinRec *self = (NoteinRec *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    self->inputp.stream = Asig_GetStream(inputp,frames);
    if (!self->inputp.stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->inputp.object = Py_NewRef(inputp);
    self->inputv.stream = Asig_GetStream(inputv,frames);
    if (!self->inputv.stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->inputv.object = Py_NewRef(inputv);
    if (record_error(
        asig_notein_rec_init_from_server(
            &self->dsp,
            server,
            self->inputp.stream->core,
            self->inputv.stream->core,
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(NoteinRec_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed control properties. */
static PyGetSetDef NoteinRec_getset[] = {
    {"inputp",(getter)NoteinRec_get_inputp,(setter)NoteinRec_set_inputp,NULL,NULL},
    {"inputv",(getter)NoteinRec_get_inputv,(setter)NoteinRec_set_inputv,NULL,NULL},
    {NULL}
};

/* Immutable stream identities. */
static PyMemberDef NoteinRec_members[] = {
    {"server",T_OBJECT_EX,offsetof(NoteinRec,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(NoteinRec,stream),READONLY,"stream."},
    {NULL}
};

/* Public scheduling, control and data-access methods. */
static PyMethodDef NoteinRec_methods[] = {
    {"getServer",(PyCFunction)NoteinRec_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)NoteinRec_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)NoteinRec_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)NoteinRec_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"getData",(PyCFunction)NoteinRec_getData,METH_NOARGS,"getData."},
    {"setInputp",(PyCFunction)NoteinRec_setInputp,METH_O,"setInputp."},
    {"setInputv",(PyCFunction)NoteinRec_setInputv,METH_O,"setInputv."},
    {NULL}
};

/* Runtime-specific heap type definition. */
static PyType_Slot NoteinRecType_slots[] = {
    {Py_tp_dealloc,NoteinRec_dealloc},
    {Py_tp_traverse,NoteinRec_traverse},
    {Py_tp_clear,NoteinRec_clear},
    {Py_tp_methods,NoteinRec_methods},
    {Py_tp_members,NoteinRec_members},
    {Py_tp_getset,NoteinRec_getset},
    {Py_tp_new,NoteinRec_new},
    {Py_tp_doc,"NoteinRec native recording/playback adapter."},
    {0,NULL}
};

/* Public name and GC ownership flags. */
static PyType_Spec NoteinRecType_spec = {
    "_pyo.NoteinRec_base",
    sizeof(NoteinRec),
    0,
    Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE|Py_TPFLAGS_HAVE_GC,
    NoteinRecType_slots,
};

PyTypeObject *PyoCreateNoteinRecType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&NoteinRecType_spec,NULL);
}

/* Python owners and concrete native NoteinRead state. */
typedef struct
{
    asig_audio_HEAD
    TriggerStream *trig_stream;
    asig_notein_read dsp;
} NoteinRead;

static void NoteinRead_compute(NoteinRead *self)
{
    asig_notein_read_process(&self->dsp);
}

static int NoteinRead_traverse(NoteinRead *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->trig_stream);

    return 0;
}

static int NoteinRead_clear(NoteinRead *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    if (self->trig_stream)
    {
        self->trig_stream->data = NULL;
        Py_CLEAR(self->trig_stream->owner);
        Py_CLEAR(self->trig_stream);
    }

    asig_notein_read_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void NoteinRead_dealloc(NoteinRead *self)
{
    pyo_GC_UNTRACK(self);
    NoteinRead_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *NoteinRead_getServer(NoteinRead *self)
{
    GET_SERVER
}

static PyObject *NoteinRead_getStream(NoteinRead *self)
{
    GET_STREAM
}

static PyObject *NoteinRead_play(NoteinRead *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
    if (result)
    {
        asig_notein_read_reset(&self->dsp);
    }

    return result;
}

static PyObject *NoteinRead_stop(NoteinRead *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Stop(&self->dsp.base,args,kwds);
    if (result)
    {
        self->dsp.go = 0;
    }

    return result;
}

static PyObject *NoteinRead_setMul(NoteinRead *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *NoteinRead_setAdd(NoteinRead *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *NoteinRead_setDiv(NoteinRead *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *NoteinRead_setSub(NoteinRead *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *NoteinRead_multiply(NoteinRead *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *NoteinRead_add(NoteinRead *self, PyObject *arg)
{
    ADD
}

static PyObject *NoteinRead_sub(NoteinRead *self, PyObject *arg)
{
    SUB
}

static PyObject *NoteinRead_div(NoteinRead *self, PyObject *arg)
{
    DIV
}

static PyObject *NoteinRead_inplace_multiply(NoteinRead *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *NoteinRead_inplace_add(NoteinRead *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *NoteinRead_inplace_sub(NoteinRead *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *NoteinRead_inplace_div(NoteinRead *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *NoteinRead_get_mul(NoteinRead *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int NoteinRead_set_mul(NoteinRead *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = NoteinRead_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *NoteinRead_get_add(NoteinRead *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int NoteinRead_set_add(NoteinRead *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = NoteinRead_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *NoteinRead_getTriggerStream(NoteinRead *self)
{
    if (!self->trig_stream || !self->trig_stream->data)
    {
        PyErr_SetString(PyExc_RuntimeError,"Detached completion stream.");
        return NULL;
    }

    if (!self->trig_stream->owner)
    {
        self->trig_stream->owner = Py_NewRef(self);
    }

    return Py_NewRef(self->trig_stream);
}

static PyObject *NoteinRead_setValues(NoteinRead *self, PyObject *arg)
{
    size_t count = 0;
    asig_sample *values = record_values(arg,&count);
    if (!values)
    {
        return NULL;
    }

    asig_status status = asig_notein_read_set_values(&self->dsp,values,count);
    PyMem_Free(values);
    if (record_error(status) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *NoteinRead_setLoop(NoteinRead *self, PyObject *arg)
{
    long loop = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (loop < 0 || loop > 1 || record_error(asig_notein_read_set_loop(&self->dsp,(int)loop)) < 0)
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_ValueError,"Loop must be zero or one.");
        }

        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *NoteinRead_setTimestamps(NoteinRead *self, PyObject *arg)
{
    size_t count = 0;
    int64_t *timestamps = record_timestamps(arg,self->dsp.base.sr,&count);
    if (!timestamps)
    {
        return NULL;
    }

    asig_status status = asig_notein_read_set_timestamps(&self->dsp,timestamps,count);
    PyMem_Free(timestamps);
    if (record_error(status) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *NoteinRead_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *values, *timestamps, *mul=NULL, *add=NULL;
    int loop=0;
    /* Public constructor keyword order. */
    static char *keywords[] = {"values","timestamps","loop","mul","add",NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"OO|iOO",keywords,&values,&timestamps,&loop,&mul,&add))
    {
        return NULL;
    }

    NoteinRead *self = (NoteinRead *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    (void)frames;
    size_t count = 0;
    asig_sample *copied = record_values(values,&count);
    if (!copied)
    {
        Py_DECREF(self);
        return NULL;
    }

    size_t timestamp_count = 0;
    int64_t *times = record_timestamps(timestamps,asig_server_get_sample_rate(server),&timestamp_count);
    if (!times)
    {
        PyMem_Free(copied);
        Py_DECREF(self);
        return NULL;
    }

    asig_status status = asig_notein_read_init_from_server(
        &self->dsp,
        server,
        copied,
        count,
        times,
        timestamp_count,
        loop,
        NULL
    );
    PyMem_Free(copied);
    PyMem_Free(times);
    if (record_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (mul)
    {
        PyObject *result = NoteinRead_setMul(self,mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = NoteinRead_setAdd(self,add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    self->trig_stream = (TriggerStream *)PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM)->tp_alloc(
        PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM),
        0
    );
    if (!self->trig_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->trig_stream->data = self->dsp.trigs_buffer;
    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(NoteinRead_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed control properties. */
static PyGetSetDef NoteinRead_getset[] = {
    {"mul",(getter)NoteinRead_get_mul,(setter)NoteinRead_set_mul,NULL,NULL},
    {"add",(getter)NoteinRead_get_add,(setter)NoteinRead_set_add,NULL,NULL},
    {NULL}
};

/* Immutable stream identities. */
static PyMemberDef NoteinRead_members[] = {
    {"server",T_OBJECT_EX,offsetof(NoteinRead,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(NoteinRead,stream),READONLY,"stream."},
    {"trig_stream",T_OBJECT_EX,offsetof(NoteinRead,trig_stream),READONLY,"trig_stream."},
    {NULL}
};

/* Public scheduling, control and data-access methods. */
static PyMethodDef NoteinRead_methods[] = {
    {"getServer",(PyCFunction)NoteinRead_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)NoteinRead_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)NoteinRead_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)NoteinRead_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"setMul",(PyCFunction)NoteinRead_setMul,METH_O,"setMul."},
    {"setAdd",(PyCFunction)NoteinRead_setAdd,METH_O,"setAdd."},
    {"setSub",(PyCFunction)NoteinRead_setSub,METH_O,"setSub."},
    {"setDiv",(PyCFunction)NoteinRead_setDiv,METH_O,"setDiv."},
    {"_getTriggerStream",(PyCFunction)NoteinRead_getTriggerStream,METH_NOARGS,"_getTriggerStream."},
    {"setValues",(PyCFunction)NoteinRead_setValues,METH_O,"setValues."},
    {"setLoop",(PyCFunction)NoteinRead_setLoop,METH_O,"setLoop."},
    {"setTimestamps",(PyCFunction)NoteinRead_setTimestamps,METH_O,"setTimestamps."},
    {NULL}
};

/* Runtime-specific heap type definition. */
static PyType_Slot NoteinReadType_slots[] = {
    {Py_tp_dealloc,NoteinRead_dealloc},
    {Py_tp_traverse,NoteinRead_traverse},
    {Py_tp_clear,NoteinRead_clear},
    {Py_tp_methods,NoteinRead_methods},
    {Py_tp_members,NoteinRead_members},
    {Py_tp_getset,NoteinRead_getset},
    {Py_tp_new,NoteinRead_new},
    {Py_tp_doc,"NoteinRead native recording/playback adapter."},
    {Py_nb_add,NoteinRead_add},
    {Py_nb_subtract,NoteinRead_sub},
    {Py_nb_multiply,NoteinRead_multiply},
    {Py_nb_true_divide,NoteinRead_div},
    {Py_nb_inplace_add,NoteinRead_inplace_add},
    {Py_nb_inplace_subtract,NoteinRead_inplace_sub},
    {Py_nb_inplace_multiply,NoteinRead_inplace_multiply},
    {Py_nb_inplace_true_divide,NoteinRead_inplace_div},
    {0,NULL}
};

/* Public name and GC ownership flags. */
static PyType_Spec NoteinReadType_spec = {
    "_pyo.NoteinRead_base",
    sizeof(NoteinRead),
    0,
    Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE|Py_TPFLAGS_HAVE_GC,
    NoteinReadType_slots,
};

PyTypeObject *PyoCreateNoteinReadType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&NoteinReadType_spec,NULL);
}
