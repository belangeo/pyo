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
#include <object.h>
#include "structmember.h"
#include "pyomodule.h"
#include "streammodule.h"
#include "servermodule.h"
#include "asigmodule.h"
#include "tablemodule.h"
#include "dummymodule.h"
#include "wind.h"
#include "fft.h"
#include "new_table.h"
#include "pad_synth_table.h"
#include "shared_table.h"
#include "snd_table.h"
#include "table_rec.h"
#include "trig_table_rec.h"
#include "table_put.h"
#include "table_morph.h"
#include "table_rec_time_stream.h"
#include "trig_table_rec_time_stream.h"
#include "table_rec_time_stream.h"
#include "trig_table_rec_time_stream.h"
#include "harm_table.h"
#include "cheby_table.h"
#include "hann_table.h"
#include "sinc_table.h"
#include "win_table.h"
#include "para_table.h"
#include "lin_table.h"
#include "log_table.h"
#include "cos_table.h"
#include "cos_log_table.h"
#include "curve_table.h"
#include "exp_table.h"
#include "atan_table.h"

#include <limits.h>
#include <math.h>
#include <time.h>

#if !defined(_WIN32) && !defined(_WIN64)
#include <fcntl.h>
#include <sys/mman.h>
#endif // !defined(_WIN32) && !defined(_WIN64)

#include "tablemodule.h"

/*************************/
/* TableStream structure */
/*************************/
static int TableStream_traverse(TableStream *self, visitproc visit, void *arg)
{
    Py_VISIT(self->owner);
    return 0;
}

static int TableStream_clear(TableStream *self)
{
    self->core = NULL;
    Py_CLEAR(self->owner);

    return 0;
}

static void TableStream_dealloc(TableStream *self)
{
    PyObject_GC_UnTrack(self);
    TableStream_clear(self);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *TableStream_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    return type->tp_alloc(type, 0);
}

void TableStream_setOwner(TableStream *self, PyObject *owner)
{
    if (self->owner != owner)
    {
        Py_XINCREF(owner);
        Py_XSETREF(self->owner, owner);
    }
}

int TableStream_checkResize(TableStream *self)
{
    if (self && self->exports)
    {
        PyErr_SetString(PyExc_BufferError, "Cannot replace table storage while buffers are exported.");
        return -1;
    }

    return 0;
}

MYFLT *TableStream_getData(TableStream *self)
{
    return self->core ? self->core->data : NULL;
}



T_SIZE_T TableStream_getSize(TableStream *self)
{
    return self->core ? (T_SIZE_T)self->core->size : 0;
}



double TableStream_getSamplingRate(TableStream *self)
{
    return self->core ? self->core->sampling_rate : 0;
}

static int TableStream_getBuffer(PyObject *object, Py_buffer *view, int flags)
{
    TableStream *self = (TableStream *)object;
    if (!self->core || !self->core->data || !asig_table_size_is_valid(self->core->size) ||
        self->core->size > PY_SSIZE_T_MAX / sizeof(MYFLT))
    {
        PyErr_SetString(PyExc_BufferError, "Table storage is unavailable or too large.");
        return -1;
    }

    if (PyBuffer_FillInfo(view, object, self->core->data, (Py_ssize_t)(self->core->size * sizeof(MYFLT)), 0, flags) < 0)
    {
        return -1;
    }

    self->shape[0] = (Py_ssize_t)self->core->size;
    view->itemsize = sizeof(MYFLT);
    view->format = flags & PyBUF_FORMAT ? TYPE_F : NULL;
    view->shape = flags & PyBUF_ND ? self->shape : NULL;

    self->exports++;

    return 0;
}

static void TableStream_releaseBuffer(PyObject *object, Py_buffer *view)
{
    TableStream *self = (TableStream *)object;
    self->exports--;
}

static PyType_Slot TableStreamType_slots[] =
{
    {Py_tp_dealloc, TableStream_dealloc},
    {Py_tp_doc, "TableStream objects. For internal use only. Must never be instantiated by the user."},
    {Py_bf_getbuffer, TableStream_getBuffer},
    {Py_bf_releasebuffer, TableStream_releaseBuffer},
    {Py_tp_traverse, TableStream_traverse},
    {Py_tp_clear, TableStream_clear},
    {Py_tp_new, TableStream_new},
    {0, NULL}
};

static PyType_Spec TableStreamType_spec =
{
    "_pyo.TableStream",
    sizeof(TableStream),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TableStreamType_slots
};

PyTypeObject *
PyoCreateTableStreamType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TableStreamType_spec, NULL);
}

/* Shared Python ownership and conversion adapter for native table owners. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    TableStream *tablestream;
    asig_data_table *storage;
    asig_status (*resize)(void *object, size_t size);
    void *object;
    size_t minimum_size;
    size_t maximum_size;
} AsigTableOwner;

static MYFLT *AsigTableOwner_parseList(PyObject *arg, Py_ssize_t *size)
{
    if (!PyList_Check(arg))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a list of samples.");
        return NULL;
    }

    *size = PyList_GET_SIZE(arg);
    if (*size <= 0 || (size_t)*size > SIZE_MAX / sizeof(MYFLT))
    {
        PyErr_SetString(PyExc_ValueError, "A table must contain at least one sample.");
        return NULL;
    }

    MYFLT *samples = PyMem_Malloc((size_t)*size *sizeof(*samples));
    if (!samples)
    {
        PyErr_NoMemory();
        return NULL;
    }

    PyObject *snapshot = PyList_GetSlice(arg, 0, *size);
    if (!snapshot)
    {
        PyMem_Free(samples);
        return NULL;
    }

    for (Py_ssize_t i = 0; i < *size; i++)
    {
        samples[i] = PyFloat_AsDouble(PyList_GET_ITEM(snapshot, i));
        if (PyErr_Occurred())
        {
            Py_DECREF(snapshot);
            PyMem_Free(samples);
            return NULL;
        }
    }

    Py_DECREF(snapshot);

    return samples;
}

static PyObject *AsigTableOwner_setTable(AsigTableOwner *self, PyObject *arg)
{
    Py_ssize_t size;
    MYFLT *samples = AsigTableOwner_parseList(arg, &size);
    if (!samples)
    {
        return NULL;
    }

    if ((size_t)size != self->storage->table.size)
    {
        PyMem_Free(samples);
        PyErr_SetString(PyExc_TypeError, "New table must have the same size.");
        return NULL;
    }

    asig_table_set(&self->storage->table, samples);

    PyMem_Free(samples);

    Py_RETURN_NONE;
}

static PyObject *AsigTableOwner_setData(AsigTableOwner *self, PyObject *arg)
{
    Py_ssize_t size;
    MYFLT *samples = AsigTableOwner_parseList(arg, &size);
    if (!samples)
    {
        return NULL;
    }

    if ((size_t)size != self->storage->table.size)
    {
        if (TableStream_checkResize(self->tablestream) < 0)
        {
            PyMem_Free(samples);
            return NULL;
        }

        if ((size_t)size < self->minimum_size || (size_t)size > self->maximum_size)
        {
            PyMem_Free(samples);
            PyErr_SetString(PyExc_ValueError, "Invalid size for this concrete table owner.");
            return NULL;
        }

        asig_status status = self->resize ? self->resize(self->object, (size_t)size) :
            asig_data_table_resize(self->storage, (size_t)size);
        if (status != ASIG_OK)
        {
            PyMem_Free(samples);
            return PyErr_NoMemory();
        }
    }

    asig_table_set(&self->storage->table, samples);

    PyMem_Free(samples);

    Py_RETURN_NONE;
}

static PyObject *AsigTableOwner_getServer(AsigTableOwner *self)
{
    GET_SERVER
}

static PyObject *AsigTableOwner_getTableStream(AsigTableOwner *self)
{
    GET_TABLE_STREAM
}

static PyObject *AsigTableOwner_getSize(AsigTableOwner *self)
{

    return PyLong_FromSize_t(self->storage->table.size);
}

static PyObject *AsigTableOwner_getRate(AsigTableOwner *self)
{
    double rate = asig_server_get_sample_rate(&((Server *)self->server)->dsp);

    return PyFloat_FromDouble((MYFLT)rate / self->storage->table.size);
}

static PyObject *AsigTableOwner_getTable(AsigTableOwner *self)
{
    PyObject *samples = PyList_New((Py_ssize_t)self->storage->table.size);
    if (!samples)
    {
        return NULL;
    }

    for (Py_ssize_t i = 0; i < (Py_ssize_t)self->storage->table.size; i++)
    {
        PyObject *value = PyFloat_FromDouble(self->storage->table.data[i]);
        if (!value)
        {
            Py_DECREF(samples);
            return NULL;
        }

        PyList_SET_ITEM(samples, i, value);
    }

    return samples;
}

static PyObject *AsigTableOwner_getViewTable(AsigTableOwner *self, PyObject *args, PyObject *kwds)
{
    PyObject *size;
    int width = 500, height = 200;

    static char *keywords[] = {"size", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O", keywords, &size))
    {
        return NULL;
    }

    if (PyTuple_Check(size) || PyList_Check(size))
    {
        PyObject *sequence = PySequence_Fast(size, "Expected drawing dimensions.");
        if (!sequence)
        {
            return NULL;
        }

        if (PySequence_Fast_GET_SIZE(sequence) != 2)
        {
            Py_DECREF(sequence);
            PyErr_SetString(PyExc_ValueError, "Expected width and height.");
            return NULL;
        }

        width = PyLong_AsLong(PySequence_Fast_GET_ITEM(sequence, 0));
        height = PyLong_AsLong(PySequence_Fast_GET_ITEM(sequence, 1));

        Py_DECREF(sequence);
        if (PyErr_Occurred())
        {
            return NULL;
        }
    }

    if (width <= 0 || height <= 0)
    {
        PyErr_SetString(PyExc_ValueError, "Drawing dimensions must be positive.");
        return NULL;
    }

    int amplitude = height / 2 - 2;
    float step = (float)self->storage->table.size / (float)width;

    PyObject *samples = PyList_New(width);
    if (!samples)
    {
        return NULL;
    }

    for (int i = 0; i < width; i++)
    {
        int y = self->storage->table.data[(ptrdiff_t)(i *step)] *amplitude + amplitude + 2;
        PyObject *point = Py_BuildValue("(ii)", i, height - y);
        if (!point)
        {
            Py_DECREF(samples);
            return NULL;
        }

        PyList_SET_ITEM(samples, i, point);
    }

    return samples;
}

static PyObject *AsigTableOwner_reset(AsigTableOwner *self)
{
    asig_table_reset(&self->storage->table);
    Py_RETURN_NONE;
}

static PyObject *AsigTableOwner_removeDC(AsigTableOwner *self)
{
    asig_table_remove_dc(&self->storage->table);
    Py_RETURN_NONE;
}

static PyObject *AsigTableOwner_reverse(AsigTableOwner *self)
{
    asig_table_reverse(&self->storage->table);
    Py_RETURN_NONE;
}

static PyObject *AsigTableOwner_invert(AsigTableOwner *self)
{
    asig_table_invert(&self->storage->table);
    Py_RETURN_NONE;
}

static PyObject *AsigTableOwner_rectify(AsigTableOwner *self)
{
    asig_table_rectify(&self->storage->table);
    Py_RETURN_NONE;
}

static PyObject *AsigTableOwner_normalize(AsigTableOwner *self, PyObject *args, PyObject *kwds)
{
    MYFLT level = .99;

    static char *keywords[] = {"level", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_F, keywords, &level))
    {
        return NULL;
    }

    asig_table_normalize(&self->storage->table, level);
    Py_RETURN_NONE;
}

static PyObject *AsigTableOwner_bipolarGain(AsigTableOwner *self, PyObject *args, PyObject *kwds)
{
    MYFLT positive = 1, negative = 1;

    static char *keywords[] = {"gpos", "gneg", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE__FF, keywords, &positive, &negative))
    {
        return NULL;
    }

    asig_table_bipolar_gain(&self->storage->table, positive, negative);
    Py_RETURN_NONE;
}

static PyObject *AsigTableOwner_pow(AsigTableOwner *self, PyObject *args, PyObject *kwds)
{
    MYFLT exponent;

    static char *keywords[] = {"exp", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_F, keywords, &exponent))
    {
        return NULL;
    }

    asig_table_power(&self->storage->table, exponent);
    Py_RETURN_NONE;
}

static PyObject *AsigTableOwner_lowpass(AsigTableOwner *self, PyObject *args, PyObject *kwds)
{
    MYFLT frequency;

    static char *keywords[] = {"freq", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_F, keywords, &frequency))
    {
        return NULL;
    }

    asig_table_lowpass(&self->storage->table, frequency, asig_server_get_sample_rate(&((Server *)self->server)->dsp));
    Py_RETURN_NONE;
}

static PyObject *AsigTableOwner_fadein(AsigTableOwner *self, PyObject *args, PyObject *kwds)
{
    MYFLT duration;
    int shape = ASIG_TABLE_FADE_LINEAR;

    static char *keywords[] = {"dur", "shape", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_F_I, keywords, &duration, &shape))
    {
        return NULL;
    }

    asig_table_fade(
        &self->storage->table,
        duration,
        (asig_table_fade_shape)shape,
        0,
        asig_server_get_sample_rate(&((Server *)self->server)->dsp)
    );
    Py_RETURN_NONE;
}

static PyObject *AsigTableOwner_fadeout(AsigTableOwner *self, PyObject *args, PyObject *kwds)
{
    MYFLT duration;
    int shape = ASIG_TABLE_FADE_LINEAR;

    static char *keywords[] = {"dur", "shape", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_F_I, keywords, &duration, &shape))
    {
        return NULL;
    }

    asig_table_fade(
        &self->storage->table,
        duration,
        (asig_table_fade_shape)shape,
        1,
        asig_server_get_sample_rate(&((Server *)self->server)->dsp)
    );
    Py_RETURN_NONE;
}

static PyObject *AsigTableOwner_rotate(AsigTableOwner *self, PyObject *args, PyObject *kwds)
{
    Py_ssize_t position;

    static char *keywords[] = {"pos", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "n", keywords, &position))
    {
        return NULL;
    }

    asig_table_rotate(&self->storage->table, position);
    Py_RETURN_NONE;
}

static int AsigTableOwner_index(AsigTableOwner *self, Py_ssize_t *position)
{
    Py_ssize_t size = (Py_ssize_t)self->storage->table.size;
    if (*position < -size || *position >= size)
    {
        PyErr_SetString(PyExc_IndexError, "Position outside table boundaries.");
        return -1;
    }

    if (*position < 0)
    {
        *position += size;
    }

    return 0;
}

static PyObject *AsigTableOwner_put(AsigTableOwner *self, PyObject *args, PyObject *kwds)
{
    MYFLT value;
    Py_ssize_t position = 0;

    static char *keywords[] = {"value", "pos", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_F_N, keywords, &value, &position) ||
        AsigTableOwner_index(self, &position) < 0)
    {
        return NULL;
    }

    self->storage->table.data[position] = value;
    Py_RETURN_NONE;
}

static PyObject *AsigTableOwner_get(AsigTableOwner *self, PyObject *args, PyObject *kwds)
{
    Py_ssize_t position;

    static char *keywords[] = {"pos", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "n", keywords, &position) || AsigTableOwner_index(self, &position) < 0)
    {
        return NULL;
    }

    return PyFloat_FromDouble(self->storage->table.data[position]);
}

static PyObject *AsigTableOwner_copy(AsigTableOwner *self, PyObject *arg)
{
    TableStream *source = Asig_GetTable(arg);
    if (!source)
    {
        return NULL;
    }

    if (source->core->size < self->storage->table.size)
    {
        Py_DECREF(source);
        PyErr_SetString(PyExc_ValueError, "Source table is too short.");
        return NULL;
    }

    asig_table_set(&self->storage->table, source->core->data);
    Py_DECREF(source);
    Py_RETURN_NONE;
}

static PyObject *AsigTableOwner_copyData(AsigTableOwner *self, PyObject *args, PyObject *kwds)
{
    PyObject *object;
    Py_ssize_t source_pos = 0, destination_pos = 0, length = -1;

    static char *keywords[] = {"table", "srcpos", "destpos", "length", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|nnn", keywords, &object, &source_pos, &destination_pos, &length))
    {
        return NULL;
    }

    TableStream *source = Asig_GetTable(object);
    if (!source)
    {
        return NULL;
    }

    Py_ssize_t size = (Py_ssize_t)source->core->size;
    Py_ssize_t destination_size = (Py_ssize_t)self->storage->table.size;
    if (source_pos < -size || source_pos >= size || AsigTableOwner_index(self, &destination_pos) < 0)
    {
        Py_DECREF(source);
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_IndexError, "Source position outside table boundaries.");
        }

        return NULL;
    }

    if (source_pos < 0)
    {
        source_pos += size;
    }

    if (length < 0)
    {
        length = size < destination_size ? size : destination_size;
    }

    if (length > size - source_pos)
    {
        length = size - source_pos;
    }

    if (length > destination_size - destination_pos)
    {
        length = destination_size - destination_pos;
    }

    asig_table_copy(&self->storage->table, source->core, source_pos, destination_pos, length);
    Py_DECREF(source);
    Py_RETURN_NONE;
}

static PyObject *AsigTableOwner_arithmetic(AsigTableOwner *self, PyObject *arg, asig_table_operation operation)
{
    if (PyNumber_Check(arg))
    {
        double scalar = PyFloat_AsDouble(arg);
        if (PyErr_Occurred())
        {
            return NULL;
        }

        asig_table_arithmetic(&self->storage->table, NULL, 0, scalar, operation);
    }
    else if (PyList_Check(arg))
    {
        if (PyList_GET_SIZE(arg) == 0)
        {
            Py_RETURN_NONE;
        }

        Py_ssize_t size = PyList_GET_SIZE(arg);
        double *values = PyMem_Malloc((size_t)size *sizeof(*values));
        if (!values)
        {
            return PyErr_NoMemory();
        }

        for (Py_ssize_t i = 0; i < size; i++)
        {
            values[i] = PyFloat_AsDouble(PyList_GET_ITEM(arg, i));
            if (PyErr_Occurred())
            {
                PyMem_Free(values);
                return NULL;
            }
        }

        asig_table_arithmetic_values(&self->storage->table, values, size, operation);
        PyMem_Free(values);
    }
    else
    {
        TableStream *source = Asig_GetTable(arg);
        if (!source)
        {
            return NULL;
        }

        asig_table_arithmetic(&self->storage->table, source->core->data, source->core->size, 0, operation);
        Py_DECREF(source);
    }

    Py_RETURN_NONE;
}

static PyObject *AsigTableOwner_add(AsigTableOwner *self, PyObject *arg)
{

    return AsigTableOwner_arithmetic(self, arg, ASIG_TABLE_ADD);
}

static PyObject *AsigTableOwner_sub(AsigTableOwner *self, PyObject *arg)
{

    return AsigTableOwner_arithmetic(self, arg, ASIG_TABLE_SUB);
}

static PyObject *AsigTableOwner_mul(AsigTableOwner *self, PyObject *arg)
{

    return AsigTableOwner_arithmetic(self, arg, ASIG_TABLE_MUL);
}

static PyObject *AsigTableOwner_div(AsigTableOwner *self, PyObject *arg)
{

    return AsigTableOwner_arithmetic(self, arg, ASIG_TABLE_DIV);
}

/* Initialize the server/descriptor adapter after native allocation. */
static int AsigTableOwner_bind(AsigTableOwner *self, asig_data_table *storage)
{
    self->storage = storage;
    self->minimum_size = 1;
    self->maximum_size = PTRDIFF_MAX;
    self->server = PyServer_get_server();
    Py_XINCREF(self->server);
    if (!self->server)
    {
        PyErr_SetString(PyExc_RuntimeError, "A server is required.");
        return -1;
    }

    PyTypeObject *type = PyoType_GetCurrent(PYO_RUNTIME_TYPE_TABLE_STREAM);
    self->tablestream = (TableStream *)type->tp_alloc(type, 0);
    if (!self->tablestream)
    {
        return -1;
    }

    self->tablestream->core = &storage->table;

    return 0;
}

/* Detach borrowers before native storage is destroyed. */
static void AsigTableOwner_detach(AsigTableOwner *self)
{
    if (self->tablestream)
    {
        self->tablestream->core = NULL;
        Py_CLEAR(self->tablestream->owner);
    }

    Py_CLEAR(self->tablestream);
    Py_CLEAR(self->server);
}

/* Translate native argument/allocation errors into Python exceptions. */
static int Table_nativeStatus(asig_status status)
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
        PyErr_SetString(PyExc_OSError, "Table resource I/O failed.");
    }
    else
    {
        PyErr_SetString(PyExc_ValueError, "Invalid table size, points, or generation parameters.");
    }

    return -1;
}

/* Validate Python breakpoint structure before numeric conversion. */
static int Table_validatePoints(PyObject *points, T_SIZE_T size);

/* Convert breakpoint positions and values before numerical generation. */
static asig_table_point *Table_parsePoints(PyObject *list, size_t size, size_t *count)
{
    if (!PyList_Check(list))
    {
        PyErr_SetString(PyExc_TypeError, "Table points must be a list of pairs.");
        return NULL;
    }

    *count = (size_t)PyList_GET_SIZE(list);
    if (*count < 2 || *count > size + 1 || *count > SIZE_MAX / sizeof(asig_table_point))
    {
        PyErr_SetString(PyExc_ValueError, "Invalid table point count.");
        return NULL;
    }

    PyObject *snapshot = PyList_GetSlice(list, 0, (Py_ssize_t)*count);
    if (!snapshot)
    {
        return NULL;
    }

    asig_table_point *points = PyMem_Malloc(*count * sizeof(*points));
    if (!points)
    {
        Py_DECREF(snapshot);
        PyErr_NoMemory();
        return NULL;
    }

    for (size_t i = 0; i < *count; i++)
    {
        PyObject *point = PyList_GET_ITEM(snapshot, (Py_ssize_t)i);
        if (!PyTuple_Check(point) || PyTuple_GET_SIZE(point) != 2)
        {
            PyErr_SetString(PyExc_TypeError, "Each table point must be a position/value pair.");
            goto error;
        }

        PyObject *position = PyNumber_Long(PyTuple_GET_ITEM(point, 0));
        if (!position)
        {
            goto error;
        }

        points[i].position = PyLong_AsSsize_t(position);
        Py_DECREF(position);
        if (PyErr_Occurred())
        {
            goto error;
        }

        points[i].value = PyFloat_AsDouble(PyTuple_GET_ITEM(point, 1));
        if (PyErr_Occurred())
        {
            goto error;
        }

        if (points[i].position < 0 || (size_t)points[i].position > size ||
            (i && points[i].position <= points[i - 1].position))
        {
            PyErr_SetString(PyExc_ValueError, "Point positions must increase strictly within table boundaries.");
            goto error;
        }
    }

    Py_DECREF(snapshot);

    return points;

error:
    Py_DECREF(snapshot);
    PyMem_Free(points);

    return NULL;
}

/***********************/
/* HarmTable structure */
/***********************/
/* Python ownership adapter for HarmTable. */
typedef struct
{
    AsigTableOwner owner;
    asig_harm_table dsp;
    PyObject *amplist;
} HarmTable;

static void HarmTable_generate(HarmTable *self)
{
    if (PyList_Check(self->amplist) && PyList_GET_SIZE(self->amplist) == 0)
    {
        Table_nativeStatus(asig_harm_table_generate(&self->dsp, NULL, 0));
        return;
    }

    Py_ssize_t count;
    MYFLT *values = AsigTableOwner_parseList(self->amplist, &count);
    if (!values)
    {
        return;
    }

    Table_nativeStatus(asig_harm_table_generate(&self->dsp, values, (size_t)count));
    PyMem_Free(values);
}

static int HarmTable_traverse(HarmTable *self, visitproc visit, void *arg)
{
    Py_VISIT(self->owner.server);
    Py_VISIT(self->owner.tablestream);
    Py_VISIT(self->amplist);

    return 0;
}

static int HarmTable_clear(HarmTable *self)
{
    AsigTableOwner_detach(&self->owner);
    asig_harm_table_destroy(&self->dsp);
    Py_CLEAR(self->amplist);

    return 0;
}

static void HarmTable_dealloc(HarmTable *self)
{
    pyo_GC_UNTRACK(self);
    HarmTable_clear(self);
    Py_TYPE(self)->tp_free((PyObject*)self);
}

static PyObject *HarmTable_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    Py_ssize_t size;

    PyObject *amplist = NULL;
    HarmTable *self;
    self = (HarmTable *)type->tp_alloc(type, 0);
    if (self == NULL)
    {
        return NULL;
    }

    self->amplist = PyList_New(0);
    PyObject *init = PyFloat_FromDouble(1.);
    PyList_Append(self->amplist, init);
    Py_DECREF(init);
    size = 8192;

    static char *kwlist[] = {"list", "size", NULL};

    if (! PyArg_ParseTupleAndKeywords(args, kwds, "|On", kwlist, &amplist, &size))
    {
        Py_DECREF(self);
        return NULL;
    }

    if (amplist)
    {
        Py_INCREF(amplist);
        Py_DECREF(self->amplist);
        self->amplist = amplist;
    }

    double sampling_rate = asig_server_get_sample_rate(&((Server *)PyServer_get_server())->dsp);
    if (Table_nativeStatus(asig_harm_table_init(&self->dsp, (size_t)size, sampling_rate, NULL)) < 0 ||
        AsigTableOwner_bind(&self->owner, &self->dsp.storage) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->owner.minimum_size = 2;
    self->owner.maximum_size = INT_MAX / 2;

    HarmTable_generate(self);

    if (PyErr_Occurred())
    {
        Py_DECREF(self);
        return NULL;
    }

    return (PyObject *)self;
}

static PyObject *HarmTable_setSize(HarmTable *self, PyObject *value)
{
    Py_ssize_t size = PyLong_AsSsize_t(value);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (size < 2 || size > INT_MAX / 2)
    {
        PyErr_SetString(PyExc_ValueError, "Table size must be between 2 and INT_MAX / 2.");
        return NULL;
    }

    if (TableStream_checkResize(self->owner.tablestream) < 0)
    {
        return NULL;
    }

    asig_status status = asig_data_table_resize(&self->dsp.storage, (size_t)size);
    if (Table_nativeStatus(status) < 0)
    {
        return NULL;
    }

    HarmTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *
HarmTable_replace(HarmTable *self, PyObject *value)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete the list attribute.");
        return PyLong_FromLong(-1);
    }

    if (! PyList_Check(value))
    {
        PyErr_SetString(PyExc_TypeError, "The amplitude list attribute value must be a list.");
        return PyLong_FromLong(-1);
    }

    Py_INCREF(value);
    Py_DECREF(self->amplist);
    self->amplist = value;

    HarmTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Python type metadata for HarmTable_members. */
static PyMemberDef HarmTable_members[] =
{
    {"server", T_OBJECT_EX, offsetof(HarmTable, owner.server), READONLY, "Pyo server."},
    {"tablestream", T_OBJECT_EX, offsetof(HarmTable, owner.tablestream), READONLY, "Table stream object."},
    {"amplist", T_OBJECT_EX, offsetof(HarmTable, amplist), READONLY, "Harmonics amplitude values."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for HarmTable_methods. */
static PyMethodDef HarmTable_methods[] =
{
    {"getServer", (PyCFunction)AsigTableOwner_getServer, METH_NOARGS, "Returns server object."},
    {"setTable", (PyCFunction)AsigTableOwner_setTable, METH_O, "Sets the table content from a list of floats (must be the same size as the object size)."},
    {"getTable", (PyCFunction)AsigTableOwner_getTable, METH_NOARGS, "Returns a list of table samples."},
    {
        "getViewTable", (PyCFunction)AsigTableOwner_getViewTable, METH_VARARGS | METH_KEYWORDS, "Returns a list of pixel coordinates for drawing the table."
    }
    ,
    {"getTableStream", (PyCFunction)AsigTableOwner_getTableStream, METH_NOARGS, "Returns table stream object created by this table."},
    {"normalize", (PyCFunction)AsigTableOwner_normalize, METH_VARARGS | METH_KEYWORDS, "Normalize table samples"},
    {"reset", (PyCFunction)AsigTableOwner_reset, METH_NOARGS, "Resets table samples to 0.0"},
    {"removeDC", (PyCFunction)AsigTableOwner_removeDC, METH_NOARGS, "Filter out DC offset from the table's data."},
    {"reverse", (PyCFunction)AsigTableOwner_reverse, METH_NOARGS, "Reverse the table's data in time."},
    {"invert", (PyCFunction)AsigTableOwner_invert, METH_NOARGS, "Reverse the table's data in amplitude."},
    {"rectify", (PyCFunction)AsigTableOwner_rectify, METH_NOARGS, "Positive rectification of the table's data."},
    {"bipolarGain", (PyCFunction)AsigTableOwner_bipolarGain, METH_VARARGS | METH_KEYWORDS, "Apply different amp values to positive and negative samples."},
    {"lowpass", (PyCFunction)AsigTableOwner_lowpass, METH_VARARGS | METH_KEYWORDS, "Apply a one-pole lowpass filter on table's samples."},
    {"fadein", (PyCFunction)AsigTableOwner_fadein, METH_VARARGS | METH_KEYWORDS, "Apply a gradual increase in the level of the table's samples."},
    {"fadeout", (PyCFunction)AsigTableOwner_fadeout, METH_VARARGS | METH_KEYWORDS, "Apply a gradual decrease in the level of the table's samples."},
    {"pow", (PyCFunction)AsigTableOwner_pow, METH_VARARGS | METH_KEYWORDS, "Apply a power function on each sample in the table."},
    {"copy", (PyCFunction)AsigTableOwner_copy, METH_O, "Copy data from table given in argument."},
    {"copyData", (PyCFunction)AsigTableOwner_copyData, METH_VARARGS | METH_KEYWORDS, "Copy data from table given in argument."},
    {"rotate", (PyCFunction)AsigTableOwner_rotate, METH_VARARGS | METH_KEYWORDS, "Rotate table around position as argument."},
    {"setData", (PyCFunction)AsigTableOwner_setData, METH_O, "Sets the table from samples in a text file."},
    {"setSize", (PyCFunction)HarmTable_setSize, METH_O, "Sets the size of the table in samples"},
    {"getSize", (PyCFunction)AsigTableOwner_getSize, METH_NOARGS, "Return the size of the table in samples"},
    {"getRate", (PyCFunction)AsigTableOwner_getRate, METH_NOARGS, "Return the frequency (in cps) that reads the table without pitch transposition."},
    {"put", (PyCFunction)AsigTableOwner_put, METH_VARARGS | METH_KEYWORDS, "Puts a value at specified position in the table."},
    {"get", (PyCFunction)AsigTableOwner_get, METH_VARARGS | METH_KEYWORDS, "Gets the value at specified position in the table."},
    {"replace", (PyCFunction)HarmTable_replace, METH_O, "Sets the harmonics amplitude list and generates a new waveform table."},
    {"add", (PyCFunction)AsigTableOwner_add, METH_O, "Performs table addition."},
    {"sub", (PyCFunction)AsigTableOwner_sub, METH_O, "Performs table substraction."},
    {"mul", (PyCFunction)AsigTableOwner_mul, METH_O, "Performs table multiplication."},
    {"div", (PyCFunction)AsigTableOwner_div, METH_O, "Performs table division."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for HarmTableType_slots. */
static PyType_Slot HarmTableType_slots[] =
{
    {Py_tp_dealloc, HarmTable_dealloc},
    {Py_tp_doc, "HarmTable objects. Generates a table filled with a waveform whose harmonic content correspond to a given amplitude list values."},
    {Py_tp_traverse, HarmTable_traverse},
    {Py_tp_clear, HarmTable_clear},
    {Py_tp_methods, HarmTable_methods},
    {Py_tp_members, HarmTable_members},
    {Py_tp_new, HarmTable_new},
    {0, NULL}
};

/* Python type metadata for HarmTableType_spec. */
static PyType_Spec HarmTableType_spec =
{
    "_pyo.HarmTable_base",
    sizeof(HarmTable),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    HarmTableType_slots
};

PyTypeObject *
PyoCreateHarmTableType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &HarmTableType_spec, NULL);
}

/***********************/
/* ChebyTable structure */
/***********************/
/* Python ownership adapter for ChebyTable. */
typedef struct
{
    AsigTableOwner owner;
    asig_cheby_table dsp;
    PyObject *amplist;
} ChebyTable;

static void ChebyTable_generate(ChebyTable *self)
{
    if (PyList_Check(self->amplist) && PyList_GET_SIZE(self->amplist) == 0)
    {
        Table_nativeStatus(asig_cheby_table_generate(&self->dsp, NULL, 0));
        return;
    }

    Py_ssize_t count;
    MYFLT *values = AsigTableOwner_parseList(self->amplist, &count);
    if (!values)
    {
        return;
    }

    Table_nativeStatus(asig_cheby_table_generate(&self->dsp, values, (size_t)count));
    PyMem_Free(values);
}

static int ChebyTable_traverse(ChebyTable *self, visitproc visit, void *arg)
{
    Py_VISIT(self->owner.server);
    Py_VISIT(self->owner.tablestream);
    Py_VISIT(self->amplist);

    return 0;
}

static int ChebyTable_clear(ChebyTable *self)
{
    AsigTableOwner_detach(&self->owner);
    asig_cheby_table_destroy(&self->dsp);
    Py_CLEAR(self->amplist);

    return 0;
}

static void ChebyTable_dealloc(ChebyTable *self)
{
    pyo_GC_UNTRACK(self);
    ChebyTable_clear(self);
    Py_TYPE(self)->tp_free((PyObject*)self);
}

static PyObject *ChebyTable_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    Py_ssize_t size;

    PyObject *amplist = NULL;
    ChebyTable *self;
    self = (ChebyTable *)type->tp_alloc(type, 0);
    if (self == NULL)
    {
        return NULL;
    }

    self->amplist = PyList_New(0);
    PyObject *init = PyFloat_FromDouble(1.);
    PyList_Append(self->amplist, init);
    Py_DECREF(init);
    size = 8192;

    static char *kwlist[] = {"list", "size", NULL};

    if (! PyArg_ParseTupleAndKeywords(args, kwds, "|On", kwlist, &amplist, &size))
    {
        Py_DECREF(self);
        return NULL;
    }

    if (amplist)
    {
        Py_INCREF(amplist);
        Py_DECREF(self->amplist);
        self->amplist = amplist;
    }

    double sampling_rate = asig_server_get_sample_rate(&((Server *)PyServer_get_server())->dsp);
    if (Table_nativeStatus(asig_cheby_table_init(&self->dsp, (size_t)size, sampling_rate, NULL)) < 0 ||
        AsigTableOwner_bind(&self->owner, &self->dsp.storage) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->owner.minimum_size = 2;
    self->owner.maximum_size = INT_MAX / 2;

    ChebyTable_generate(self);

    if (PyErr_Occurred())
    {
        Py_DECREF(self);
        return NULL;
    }

    return (PyObject *)self;
}

static PyObject *ChebyTable_setSize(ChebyTable *self, PyObject *value)
{
    Py_ssize_t size = PyLong_AsSsize_t(value);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (size < 2 || size > INT_MAX / 2)
    {
        PyErr_SetString(PyExc_ValueError, "Table size must be between 2 and INT_MAX / 2.");
        return NULL;
    }

    if (TableStream_checkResize(self->owner.tablestream) < 0)
    {
        return NULL;
    }

    asig_status status = asig_data_table_resize(&self->dsp.storage, (size_t)size);
    if (Table_nativeStatus(status) < 0)
    {
        return NULL;
    }

    ChebyTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *
ChebyTable_replace(ChebyTable *self, PyObject *value)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete the list attribute.");
        return PyLong_FromLong(-1);
    }

    if (! PyList_Check(value))
    {
        PyErr_SetString(PyExc_TypeError, "The amplitude list attribute value must be a list.");
        return PyLong_FromLong(-1);
    }

    Py_INCREF(value);
    Py_DECREF(self->amplist);
    self->amplist = value;

    ChebyTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *ChebyTable_getNormTable(ChebyTable *self, PyObject *value)
{
    long sym = PyLong_AsLong(value);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    size_t count = self->dsp.storage.table.size / 2;
    MYFLT *samples = PyMem_Malloc(count *sizeof(*samples));
    if (!samples)
    {
        return PyErr_NoMemory();
    }

    asig_cheby_table_normalization(&self->dsp, sym != 0, samples, count);
    PyObject *result = PyList_New((Py_ssize_t)count);
    if (result)
    {
        for (size_t i = 0; i < count; i++)
        {
            PyObject *sample = PyFloat_FromDouble(samples[i]);
            if (!sample)
            {
                Py_CLEAR(result);
                break;
            }

            PyList_SET_ITEM(result, (Py_ssize_t)i, sample);
        }
    }

    PyMem_Free(samples);

    return result;
}

/* Python type metadata for ChebyTable_members. */
static PyMemberDef ChebyTable_members[] =
{
    {"server", T_OBJECT_EX, offsetof(ChebyTable, owner.server), READONLY, "Pyo server."},
    {"tablestream", T_OBJECT_EX, offsetof(ChebyTable, owner.tablestream), READONLY, "Table stream object."},
    {"amplist", T_OBJECT_EX, offsetof(ChebyTable, amplist), READONLY, "Harmonics amplitude values."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for ChebyTable_methods. */
static PyMethodDef ChebyTable_methods[] =
{
    {"getServer", (PyCFunction)AsigTableOwner_getServer, METH_NOARGS, "Returns server object."},
    {"copy", (PyCFunction)AsigTableOwner_copy, METH_O, "Copy data from table given in argument."},
    {"copyData", (PyCFunction)AsigTableOwner_copyData, METH_VARARGS | METH_KEYWORDS, "Copy data from table given in argument."},
    {"rotate", (PyCFunction)AsigTableOwner_rotate, METH_VARARGS | METH_KEYWORDS, "Rotate table around position as argument."},
    {"setTable", (PyCFunction)AsigTableOwner_setTable, METH_O, "Sets the table content from a list of floats (must be the same size as the object size)."},
    {"getTable", (PyCFunction)AsigTableOwner_getTable, METH_NOARGS, "Returns a list of table samples."},
    {
        "getViewTable", (PyCFunction)AsigTableOwner_getViewTable, METH_VARARGS | METH_KEYWORDS, "Returns a list of pixel coordinates for drawing the table."
    }
    ,
    {"getTableStream", (PyCFunction)AsigTableOwner_getTableStream, METH_NOARGS, "Returns table stream object created by this table."},
    {"setData", (PyCFunction)AsigTableOwner_setData, METH_O, "Sets the table from samples in a text file."},
    {"normalize", (PyCFunction)AsigTableOwner_normalize, METH_VARARGS | METH_KEYWORDS, "Normalize table samples"},
    {"reset", (PyCFunction)AsigTableOwner_reset, METH_NOARGS, "Resets table samples to 0.0"},
    {"removeDC", (PyCFunction)AsigTableOwner_removeDC, METH_NOARGS, "Filter out DC offset from the table's data."},
    {"reverse", (PyCFunction)AsigTableOwner_reverse, METH_NOARGS, "Reverse the table's data."},
    {"invert", (PyCFunction)AsigTableOwner_invert, METH_NOARGS, "Reverse the table's data in amplitude."},
    {"rectify", (PyCFunction)AsigTableOwner_rectify, METH_NOARGS, "Positive rectification of the table's data."},
    {"bipolarGain", (PyCFunction)AsigTableOwner_bipolarGain, METH_VARARGS | METH_KEYWORDS, "Apply different amp values to positive and negative samples."},
    {"lowpass", (PyCFunction)AsigTableOwner_lowpass, METH_VARARGS | METH_KEYWORDS, "Apply a one-pole lowpass filter on table's samples."},
    {"fadein", (PyCFunction)AsigTableOwner_fadein, METH_VARARGS | METH_KEYWORDS, "Apply a gradual increase in the level of the table's samples."},
    {"fadeout", (PyCFunction)AsigTableOwner_fadeout, METH_VARARGS | METH_KEYWORDS, "Apply a gradual decrease in the level of the table's samples."},
    {"pow", (PyCFunction)AsigTableOwner_pow, METH_VARARGS | METH_KEYWORDS, "Apply a power function on each sample in the table."},
    {"setSize", (PyCFunction)ChebyTable_setSize, METH_O, "Sets the size of the table in samples"},
    {"getSize", (PyCFunction)AsigTableOwner_getSize, METH_NOARGS, "Return the size of the table in samples"},
    {"getRate", (PyCFunction)AsigTableOwner_getRate, METH_NOARGS, "Return the frequency (in cps) that reads the table without pitch transposition."},
    {"put", (PyCFunction)AsigTableOwner_put, METH_VARARGS | METH_KEYWORDS, "Puts a value at specified position in the table."},
    {"get", (PyCFunction)AsigTableOwner_get, METH_VARARGS | METH_KEYWORDS, "Gets the value at specified position in the table."},
    {"replace", (PyCFunction)ChebyTable_replace, METH_O, "Sets the harmonics amplitude list and generates a new waveform table."},
    {
        "getNormTable", (PyCFunction)ChebyTable_getNormTable, METH_O, "Computes and returns the normalization function for the current polynomial"
    }
    ,
    {"add", (PyCFunction)AsigTableOwner_add, METH_O, "Performs table addition."},
    {"sub", (PyCFunction)AsigTableOwner_sub, METH_O, "Performs table substraction."},
    {"mul", (PyCFunction)AsigTableOwner_mul, METH_O, "Performs table multiplication."},
    {"div", (PyCFunction)AsigTableOwner_div, METH_O, "Performs table division."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for ChebyTableType_slots. */
static PyType_Slot ChebyTableType_slots[] =
{
    {Py_tp_dealloc, ChebyTable_dealloc},
    {Py_tp_doc, "ChebyTable objects. Generates a table filled with a waveform whose harmonic content correspond to a given amplitude list values."},
    {Py_tp_traverse, ChebyTable_traverse},
    {Py_tp_clear, ChebyTable_clear},
    {Py_tp_methods, ChebyTable_methods},
    {Py_tp_members, ChebyTable_members},
    {Py_tp_new, ChebyTable_new},
    {0, NULL}
};

/* Python type metadata for ChebyTableType_spec. */
static PyType_Spec ChebyTableType_spec =
{
    "_pyo.ChebyTable_base",
    sizeof(ChebyTable),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    ChebyTableType_slots
};

PyTypeObject *
PyoCreateChebyTableType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ChebyTableType_spec, NULL);
}

/***********************/
/* HannTable structure */
/***********************/
/* Python ownership adapter for HannTable. */
typedef struct
{
    AsigTableOwner owner;
    asig_hann_table dsp;
} HannTable;

static void HannTable_generate(HannTable *self)
{
    Table_nativeStatus(asig_hann_table_generate(&self->dsp));
}

static int HannTable_traverse(HannTable *self, visitproc visit, void *arg)
{
    Py_VISIT(self->owner.server);
    Py_VISIT(self->owner.tablestream);

    return 0;
}

static int HannTable_clear(HannTable *self)
{
    AsigTableOwner_detach(&self->owner);
    asig_hann_table_destroy(&self->dsp);

    return 0;
}

static void HannTable_dealloc(HannTable *self)
{
    pyo_GC_UNTRACK(self);
    HannTable_clear(self);
    Py_TYPE(self)->tp_free((PyObject*)self);
}

static PyObject *HannTable_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    Py_ssize_t size;

    HannTable *self;
    self = (HannTable *)type->tp_alloc(type, 0);
    if (self == NULL)
    {
        return NULL;
    }

    size = 8192;

    static char *kwlist[] = {"size", NULL};

    if (! PyArg_ParseTupleAndKeywords(args, kwds, "|n", kwlist, &size))
    {
        Py_DECREF(self);
        return NULL;
    }

    double sampling_rate = asig_server_get_sample_rate(&((Server *)PyServer_get_server())->dsp);
    if (Table_nativeStatus(asig_hann_table_init(&self->dsp, (size_t)size, sampling_rate, NULL)) < 0 ||
        AsigTableOwner_bind(&self->owner, &self->dsp.storage) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->owner.minimum_size = 2;
    self->owner.maximum_size = INT_MAX / 2;

    HannTable_generate(self);

    if (PyErr_Occurred())
    {
        Py_DECREF(self);
        return NULL;
    }

    return (PyObject *)self;
}

static PyObject *HannTable_setSize(HannTable *self, PyObject *value)
{
    Py_ssize_t size = PyLong_AsSsize_t(value);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (size < 2 || size > INT_MAX / 2)
    {
        PyErr_SetString(PyExc_ValueError, "Table size must be between 2 and INT_MAX / 2.");
        return NULL;
    }

    if (TableStream_checkResize(self->owner.tablestream) < 0)
    {
        return NULL;
    }

    asig_status status = asig_data_table_resize(&self->dsp.storage, (size_t)size);
    if (Table_nativeStatus(status) < 0)
    {
        return NULL;
    }

    HannTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Python type metadata for HannTable_members. */
static PyMemberDef HannTable_members[] =
{
    {"server", T_OBJECT_EX, offsetof(HannTable, owner.server), READONLY, "Pyo server."},
    {"tablestream", T_OBJECT_EX, offsetof(HannTable, owner.tablestream), READONLY, "Table stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for HannTable_methods. */
static PyMethodDef HannTable_methods[] =
{
    {"getServer", (PyCFunction)AsigTableOwner_getServer, METH_NOARGS, "Returns server object."},
    {"copy", (PyCFunction)AsigTableOwner_copy, METH_O, "Copy data from table given in argument."},
    {"copyData", (PyCFunction)AsigTableOwner_copyData, METH_VARARGS | METH_KEYWORDS, "Copy data from table given in argument."},
    {"rotate", (PyCFunction)AsigTableOwner_rotate, METH_VARARGS | METH_KEYWORDS, "Rotate table around position as argument."},
    {"setTable", (PyCFunction)AsigTableOwner_setTable, METH_O, "Sets the table content from a list of floats (must be the same size as the object size)."},
    {"getTable", (PyCFunction)AsigTableOwner_getTable, METH_NOARGS, "Returns a list of table samples."},
    {
        "getViewTable", (PyCFunction)AsigTableOwner_getViewTable, METH_VARARGS | METH_KEYWORDS, "Returns a list of pixel coordinates for drawing the table."
    }
    ,
    {"getTableStream", (PyCFunction)AsigTableOwner_getTableStream, METH_NOARGS, "Returns table stream object created by this table."},
    {"setData", (PyCFunction)AsigTableOwner_setData, METH_O, "Sets the table from samples in a text file."},
    {"normalize", (PyCFunction)AsigTableOwner_normalize, METH_VARARGS | METH_KEYWORDS, "Normalize table samples"},
    {"reset", (PyCFunction)AsigTableOwner_reset, METH_NOARGS, "Resets table samples to 0.0"},
    {"removeDC", (PyCFunction)AsigTableOwner_removeDC, METH_NOARGS, "Filter out DC offset from the table's data."},
    {"reverse", (PyCFunction)AsigTableOwner_reverse, METH_NOARGS, "Reverse the table's data."},
    {"invert", (PyCFunction)AsigTableOwner_invert, METH_NOARGS, "Reverse the table's data in amplitude."},
    {"rectify", (PyCFunction)AsigTableOwner_rectify, METH_NOARGS, "Positive rectification of the table's data."},
    {"bipolarGain", (PyCFunction)AsigTableOwner_bipolarGain, METH_VARARGS | METH_KEYWORDS, "Apply different amp values to positive and negative samples."},
    {"lowpass", (PyCFunction)AsigTableOwner_lowpass, METH_VARARGS | METH_KEYWORDS, "Apply a one-pole lowpass filter on table's samples."},
    {"fadein", (PyCFunction)AsigTableOwner_fadein, METH_VARARGS | METH_KEYWORDS, "Apply a gradual increase in the level of the table's samples."},
    {"fadeout", (PyCFunction)AsigTableOwner_fadeout, METH_VARARGS | METH_KEYWORDS, "Apply a gradual decrease in the level of the table's samples."},
    {"pow", (PyCFunction)AsigTableOwner_pow, METH_VARARGS | METH_KEYWORDS, "Apply a power function on each sample in the table."},
    {"setSize", (PyCFunction)HannTable_setSize, METH_O, "Sets the size of the table in samples"},
    {"getSize", (PyCFunction)AsigTableOwner_getSize, METH_NOARGS, "Return the size of the table in samples"},
    {"getRate", (PyCFunction)AsigTableOwner_getRate, METH_NOARGS, "Return the frequency (in cps) that reads the table without pitch transposition."},
    {"put", (PyCFunction)AsigTableOwner_put, METH_VARARGS | METH_KEYWORDS, "Puts a value at specified position in the table."},
    {"get", (PyCFunction)AsigTableOwner_get, METH_VARARGS | METH_KEYWORDS, "Gets the value at specified position in the table."},
    {"add", (PyCFunction)AsigTableOwner_add, METH_O, "Performs table addition."},
    {"sub", (PyCFunction)AsigTableOwner_sub, METH_O, "Performs table substraction."},
    {"mul", (PyCFunction)AsigTableOwner_mul, METH_O, "Performs table multiplication."},
    {"div", (PyCFunction)AsigTableOwner_div, METH_O, "Performs table division."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for HannTableType_slots. */
static PyType_Slot HannTableType_slots[] =
{
    {Py_tp_dealloc, HannTable_dealloc},
    {Py_tp_doc, "HannTable objects. Generates a table filled with a hanning function."},
    {Py_tp_traverse, HannTable_traverse},
    {Py_tp_clear, HannTable_clear},
    {Py_tp_methods, HannTable_methods},
    {Py_tp_members, HannTable_members},
    {Py_tp_new, HannTable_new},
    {0, NULL}
};

/* Python type metadata for HannTableType_spec. */
static PyType_Spec HannTableType_spec =
{
    "_pyo.HannTable_base",
    sizeof(HannTable),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    HannTableType_slots
};

PyTypeObject *
PyoCreateHannTableType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &HannTableType_spec, NULL);
}

/***********************/
/* SincTable structure */
/***********************/
/* Python ownership adapter for SincTable. */
typedef struct
{
    AsigTableOwner owner;
    asig_sinc_table dsp;
} SincTable;

static void SincTable_generate(SincTable *self)
{
    Table_nativeStatus(asig_sinc_table_generate(&self->dsp));
}

static int SincTable_traverse(SincTable *self, visitproc visit, void *arg)
{
    Py_VISIT(self->owner.server);
    Py_VISIT(self->owner.tablestream);

    return 0;
}

static int SincTable_clear(SincTable *self)
{
    AsigTableOwner_detach(&self->owner);
    asig_sinc_table_destroy(&self->dsp);

    return 0;
}

static void SincTable_dealloc(SincTable *self)
{
    pyo_GC_UNTRACK(self);
    SincTable_clear(self);
    Py_TYPE(self)->tp_free((PyObject*)self);
}

static PyObject *SincTable_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    Py_ssize_t size;

    SincTable *self;
    self = (SincTable *)type->tp_alloc(type, 0);
    if (self == NULL)
    {
        return NULL;
    }

    size = 8192;
    self->dsp.freq = TWOPI;
    self->dsp.windowed = 0;

    static char *kwlist[] = {"freq", "windowed", "size", NULL};

    if (! PyArg_ParseTupleAndKeywords(args, kwds, TYPE__FIN, kwlist, &self->dsp.freq, &self->dsp.windowed, &size))
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_sinc_table controls = self->dsp;
    double sampling_rate = asig_server_get_sample_rate(&((Server *)PyServer_get_server())->dsp);
    if (Table_nativeStatus(asig_sinc_table_init(&self->dsp, (size_t)size, sampling_rate, NULL)) < 0 ||
        AsigTableOwner_bind(&self->owner, &self->dsp.storage) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->dsp.freq = controls.freq;
    self->dsp.windowed = controls.windowed;

    self->owner.minimum_size = 2;
    self->owner.maximum_size = INT_MAX / 2;

    SincTable_generate(self);

    if (PyErr_Occurred())
    {
        Py_DECREF(self);
        return NULL;
    }

    return (PyObject *)self;
}

static PyObject *
SincTable_setFreq(SincTable *self, PyObject *value)
{

    if (! PyNumber_Check(value))
    {
        PyErr_SetString(PyExc_TypeError, "The freq attribute value must be a number.");
        return PyLong_FromLong(-1);
    }

    self->dsp.freq = PyFloat_AsDouble(value);

    SincTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *
SincTable_setWindowed(SincTable *self, PyObject *value)
{

    if (! PyLong_Check(value))
    {
        PyErr_SetString(PyExc_TypeError, "The windowed attribute value must be a boolean.");
        return PyLong_FromLong(-1);
    }

    self->dsp.windowed = PyLong_AsLong(value);

    SincTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *SincTable_setSize(SincTable *self, PyObject *value)
{
    Py_ssize_t size = PyLong_AsSsize_t(value);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (size < 2 || size > INT_MAX / 2)
    {
        PyErr_SetString(PyExc_ValueError, "Table size must be between 2 and INT_MAX / 2.");
        return NULL;
    }

    if (TableStream_checkResize(self->owner.tablestream) < 0)
    {
        return NULL;
    }

    asig_status status = asig_data_table_resize(&self->dsp.storage, (size_t)size);
    if (Table_nativeStatus(status) < 0)
    {
        return NULL;
    }

    SincTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Python type metadata for SincTable_members. */
static PyMemberDef SincTable_members[] =
{
    {"server", T_OBJECT_EX, offsetof(SincTable, owner.server), READONLY, "Pyo server."},
    {"tablestream", T_OBJECT_EX, offsetof(SincTable, owner.tablestream), READONLY, "Table stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for SincTable_methods. */
static PyMethodDef SincTable_methods[] =
{
    {"getServer", (PyCFunction)AsigTableOwner_getServer, METH_NOARGS, "Returns server object."},
    {"copy", (PyCFunction)AsigTableOwner_copy, METH_O, "Copy data from table given in argument."},
    {"copyData", (PyCFunction)AsigTableOwner_copyData, METH_VARARGS | METH_KEYWORDS, "Copy data from table given in argument."},
    {"rotate", (PyCFunction)AsigTableOwner_rotate, METH_VARARGS | METH_KEYWORDS, "Rotate table around position as argument."},
    {"setTable", (PyCFunction)AsigTableOwner_setTable, METH_O, "Sets the table content from a list of floats (must be the same size as the object size)."},
    {"getTable", (PyCFunction)AsigTableOwner_getTable, METH_NOARGS, "Returns a list of table samples."},
    {
        "getViewTable", (PyCFunction)AsigTableOwner_getViewTable, METH_VARARGS | METH_KEYWORDS, "Returns a list of pixel coordinates for drawing the table."
    }
    ,
    {"getTableStream", (PyCFunction)AsigTableOwner_getTableStream, METH_NOARGS, "Returns table stream object created by this table."},
    {"setData", (PyCFunction)AsigTableOwner_setData, METH_O, "Sets the table from samples in a text file."},
    {"normalize", (PyCFunction)AsigTableOwner_normalize, METH_VARARGS | METH_KEYWORDS, "Normalize table samples"},
    {"reset", (PyCFunction)AsigTableOwner_reset, METH_NOARGS, "Resets table samples to 0.0"},
    {"removeDC", (PyCFunction)AsigTableOwner_removeDC, METH_NOARGS, "Filter out DC offset from the table's data."},
    {"reverse", (PyCFunction)AsigTableOwner_reverse, METH_NOARGS, "Reverse the table's data."},
    {"invert", (PyCFunction)AsigTableOwner_invert, METH_NOARGS, "Reverse the table's data in amplitude."},
    {"rectify", (PyCFunction)AsigTableOwner_rectify, METH_NOARGS, "Positive rectification of the table's data."},
    {"bipolarGain", (PyCFunction)AsigTableOwner_bipolarGain, METH_VARARGS | METH_KEYWORDS, "Apply different amp values to positive and negative samples."},
    {"lowpass", (PyCFunction)AsigTableOwner_lowpass, METH_VARARGS | METH_KEYWORDS, "Apply a one-pole lowpass filter on table's samples."},
    {"fadein", (PyCFunction)AsigTableOwner_fadein, METH_VARARGS | METH_KEYWORDS, "Apply a gradual increase in the level of the table's samples."},
    {"fadeout", (PyCFunction)AsigTableOwner_fadeout, METH_VARARGS | METH_KEYWORDS, "Apply a gradual decrease in the level of the table's samples."},
    {"pow", (PyCFunction)AsigTableOwner_pow, METH_VARARGS | METH_KEYWORDS, "Apply a power function on each sample in the table."},
    {"setSize", (PyCFunction)SincTable_setSize, METH_O, "Sets the size of the table in samples"},
    {"getSize", (PyCFunction)AsigTableOwner_getSize, METH_NOARGS, "Return the size of the table in samples"},
    {"getRate", (PyCFunction)AsigTableOwner_getRate, METH_NOARGS, "Return the frequency (in cps) that reads the table without pitch transposition."},
    {"setFreq", (PyCFunction)SincTable_setFreq, METH_O, "Sets the frequency, in radians, of the sinc function."},
    {"setWindowed", (PyCFunction)SincTable_setWindowed, METH_O, "If True, an hanning window is applied on the function."},
    {"put", (PyCFunction)AsigTableOwner_put, METH_VARARGS | METH_KEYWORDS, "Puts a value at specified position in the table."},
    {"get", (PyCFunction)AsigTableOwner_get, METH_VARARGS | METH_KEYWORDS, "Gets the value at specified position in the table."},
    {"add", (PyCFunction)AsigTableOwner_add, METH_O, "Performs table addition."},
    {"sub", (PyCFunction)AsigTableOwner_sub, METH_O, "Performs table substraction."},
    {"mul", (PyCFunction)AsigTableOwner_mul, METH_O, "Performs table multiplication."},
    {"div", (PyCFunction)AsigTableOwner_div, METH_O, "Performs table division."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for SincTableType_slots. */
static PyType_Slot SincTableType_slots[] =
{
    {Py_tp_dealloc, SincTable_dealloc},
    {Py_tp_doc, "SincTable objects. Generates a table filled with a sinc function."},
    {Py_tp_traverse, SincTable_traverse},
    {Py_tp_clear, SincTable_clear},
    {Py_tp_methods, SincTable_methods},
    {Py_tp_members, SincTable_members},
    {Py_tp_new, SincTable_new},
    {0, NULL}
};

/* Python type metadata for SincTableType_spec. */
static PyType_Spec SincTableType_spec =
{
    "_pyo.SincTable_base",
    sizeof(SincTable),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    SincTableType_slots
};

PyTypeObject *
PyoCreateSincTableType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SincTableType_spec, NULL);
}

/***********************/
/* WinTable structure  */
/***********************/
/* Python ownership adapter for WinTable. */
typedef struct
{
    AsigTableOwner owner;
    asig_win_table dsp;
} WinTable;

static void WinTable_generate(WinTable *self)
{
    Table_nativeStatus(asig_win_table_generate(&self->dsp));
}

static int WinTable_traverse(WinTable *self, visitproc visit, void *arg)
{
    Py_VISIT(self->owner.server);
    Py_VISIT(self->owner.tablestream);

    return 0;
}

static int WinTable_clear(WinTable *self)
{
    AsigTableOwner_detach(&self->owner);
    asig_win_table_destroy(&self->dsp);

    return 0;
}

static void WinTable_dealloc(WinTable *self)
{
    pyo_GC_UNTRACK(self);
    WinTable_clear(self);
    Py_TYPE(self)->tp_free((PyObject*)self);
}

static PyObject *WinTable_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    Py_ssize_t size;

    WinTable *self;
    self = (WinTable *)type->tp_alloc(type, 0);
    if (self == NULL)
    {
        return NULL;
    }

    size = 8192;
    self->dsp.type = 2;

    static char *kwlist[] = {"type", "size", NULL};

    if (! PyArg_ParseTupleAndKeywords(args, kwds, "|in", kwlist, &self->dsp.type, &size))
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_win_table controls = self->dsp;
    double sampling_rate = asig_server_get_sample_rate(&((Server *)PyServer_get_server())->dsp);
    if (Table_nativeStatus(asig_win_table_init(&self->dsp, (size_t)size, sampling_rate, NULL)) < 0 ||
        AsigTableOwner_bind(&self->owner, &self->dsp.storage) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->dsp.type = controls.type;

    self->owner.minimum_size = 2;
    self->owner.maximum_size = INT_MAX / 2;

    WinTable_generate(self);

    if (PyErr_Occurred())
    {
        Py_DECREF(self);
        return NULL;
    }

    return (PyObject *)self;
}

static PyObject *WinTable_setSize(WinTable *self, PyObject *value)
{
    Py_ssize_t size = PyLong_AsSsize_t(value);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (size < 2 || size > INT_MAX / 2)
    {
        PyErr_SetString(PyExc_ValueError, "Table size must be between 2 and INT_MAX / 2.");
        return NULL;
    }

    if (TableStream_checkResize(self->owner.tablestream) < 0)
    {
        return NULL;
    }

    asig_status status = asig_data_table_resize(&self->dsp.storage, (size_t)size);
    if (Table_nativeStatus(status) < 0)
    {
        return NULL;
    }

    WinTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *
WinTable_setType(WinTable *self, PyObject *value)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete the type attribute.");
        return PyLong_FromLong(-1);
    }

    if (! PyLong_Check(value))
    {
        PyErr_SetString(PyExc_TypeError, "The type attribute value must be an integer.");
        return PyLong_FromLong(-1);
    }

    self->dsp.type = PyLong_AsLong(value);

    WinTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Python type metadata for WinTable_members. */
static PyMemberDef WinTable_members[] =
{
    {"server", T_OBJECT_EX, offsetof(WinTable, owner.server), READONLY, "Pyo server."},
    {"tablestream", T_OBJECT_EX, offsetof(WinTable, owner.tablestream), READONLY, "Table stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for WinTable_methods. */
static PyMethodDef WinTable_methods[] =
{
    {"getServer", (PyCFunction)AsigTableOwner_getServer, METH_NOARGS, "Returns server object."},
    {"copy", (PyCFunction)AsigTableOwner_copy, METH_O, "Copy data from table given in argument."},
    {"copyData", (PyCFunction)AsigTableOwner_copyData, METH_VARARGS | METH_KEYWORDS, "Copy data from table given in argument."},
    {"rotate", (PyCFunction)AsigTableOwner_rotate, METH_VARARGS | METH_KEYWORDS, "Rotate table around position as argument."},
    {"setTable", (PyCFunction)AsigTableOwner_setTable, METH_O, "Sets the table content from a list of floats (must be the same size as the object size)."},
    {"getTable", (PyCFunction)AsigTableOwner_getTable, METH_NOARGS, "Returns a list of table samples."},
    {
        "getViewTable", (PyCFunction)AsigTableOwner_getViewTable, METH_VARARGS | METH_KEYWORDS, "Returns a list of pixel coordinates for drawing the table."
    }
    ,
    {"getTableStream", (PyCFunction)AsigTableOwner_getTableStream, METH_NOARGS, "Returns table stream object created by this table."},
    {"setData", (PyCFunction)AsigTableOwner_setData, METH_O, "Sets the table from samples in a text file."},
    {"normalize", (PyCFunction)AsigTableOwner_normalize, METH_VARARGS | METH_KEYWORDS, "Normalize table samples"},
    {"reset", (PyCFunction)AsigTableOwner_reset, METH_NOARGS, "Resets table samples to 0.0"},
    {"removeDC", (PyCFunction)AsigTableOwner_removeDC, METH_NOARGS, "Filter out DC offset from the table's data."},
    {"reverse", (PyCFunction)AsigTableOwner_reverse, METH_NOARGS, "Reverse the table's data."},
    {"invert", (PyCFunction)AsigTableOwner_invert, METH_NOARGS, "Reverse the table's data in amplitude."},
    {"rectify", (PyCFunction)AsigTableOwner_rectify, METH_NOARGS, "Positive rectification of the table's data."},
    {"bipolarGain", (PyCFunction)AsigTableOwner_bipolarGain, METH_VARARGS | METH_KEYWORDS, "Apply different amp values to positive and negative samples."},
    {"lowpass", (PyCFunction)AsigTableOwner_lowpass, METH_VARARGS | METH_KEYWORDS, "Apply a one-pole lowpass filter on table's samples."},
    {"fadein", (PyCFunction)AsigTableOwner_fadein, METH_VARARGS | METH_KEYWORDS, "Apply a gradual increase in the level of the table's samples."},
    {"fadeout", (PyCFunction)AsigTableOwner_fadeout, METH_VARARGS | METH_KEYWORDS, "Apply a gradual decrease in the level of the table's samples."},
    {"pow", (PyCFunction)AsigTableOwner_pow, METH_VARARGS | METH_KEYWORDS, "Apply a power function on each sample in the table."},
    {"setSize", (PyCFunction)WinTable_setSize, METH_O, "Sets the size of the table in samples"},
    {"getSize", (PyCFunction)AsigTableOwner_getSize, METH_NOARGS, "Return the size of the table in samples"},
    {"getRate", (PyCFunction)AsigTableOwner_getRate, METH_NOARGS, "Return the frequency (in cps) that reads the table without pitch transposition."},
    {"setType", (PyCFunction)WinTable_setType, METH_O, "Sets the type of the table."},
    {"put", (PyCFunction)AsigTableOwner_put, METH_VARARGS | METH_KEYWORDS, "Puts a value at specified position in the table."},
    {"get", (PyCFunction)AsigTableOwner_get, METH_VARARGS | METH_KEYWORDS, "Gets the value at specified position in the table."},
    {"add", (PyCFunction)AsigTableOwner_add, METH_O, "Performs table addition."},
    {"sub", (PyCFunction)AsigTableOwner_sub, METH_O, "Performs table substraction."},
    {"mul", (PyCFunction)AsigTableOwner_mul, METH_O, "Performs table multiplication."},
    {"div", (PyCFunction)AsigTableOwner_div, METH_O, "Performs table division."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for WinTableType_slots. */
static PyType_Slot WinTableType_slots[] =
{
    {Py_tp_dealloc, WinTable_dealloc},
    {Py_tp_doc, "WinTable objects. Generates a table filled with a hanning function."},
    {Py_tp_traverse, WinTable_traverse},
    {Py_tp_clear, WinTable_clear},
    {Py_tp_methods, WinTable_methods},
    {Py_tp_members, WinTable_members},
    {Py_tp_new, WinTable_new},
    {0, NULL}
};

/* Python type metadata for WinTableType_spec. */
static PyType_Spec WinTableType_spec =
{
    "_pyo.WinTable_base",
    sizeof(WinTable),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    WinTableType_slots
};

PyTypeObject *
PyoCreateWinTableType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &WinTableType_spec, NULL);
}

/***********************/
/* ParaTable structure */
/***********************/
/* Python ownership adapter for ParaTable. */
typedef struct
{
    AsigTableOwner owner;
    asig_para_table dsp;
} ParaTable;

static void ParaTable_generate(ParaTable *self)
{
    Table_nativeStatus(asig_para_table_generate(&self->dsp));
}

static int ParaTable_traverse(ParaTable *self, visitproc visit, void *arg)
{
    Py_VISIT(self->owner.server);
    Py_VISIT(self->owner.tablestream);

    return 0;
}

static int ParaTable_clear(ParaTable *self)
{
    AsigTableOwner_detach(&self->owner);
    asig_para_table_destroy(&self->dsp);

    return 0;
}

static void ParaTable_dealloc(ParaTable *self)
{
    pyo_GC_UNTRACK(self);
    ParaTable_clear(self);
    Py_TYPE(self)->tp_free((PyObject*)self);
}

static PyObject *ParaTable_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    Py_ssize_t size;

    ParaTable *self;
    self = (ParaTable *)type->tp_alloc(type, 0);
    if (self == NULL)
    {
        return NULL;
    }

    size = 8192;

    static char *kwlist[] = {"size", NULL};

    if (! PyArg_ParseTupleAndKeywords(args, kwds, "|n", kwlist, &size))
    {
        Py_DECREF(self);
        return NULL;
    }

    double sampling_rate = asig_server_get_sample_rate(&((Server *)PyServer_get_server())->dsp);
    if (Table_nativeStatus(asig_para_table_init(&self->dsp, (size_t)size, sampling_rate, NULL)) < 0 ||
        AsigTableOwner_bind(&self->owner, &self->dsp.storage) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->owner.minimum_size = 2;
    self->owner.maximum_size = INT_MAX / 2;

    ParaTable_generate(self);

    if (PyErr_Occurred())
    {
        Py_DECREF(self);
        return NULL;
    }

    return (PyObject *)self;
}

static PyObject *ParaTable_setSize(ParaTable *self, PyObject *value)
{
    Py_ssize_t size = PyLong_AsSsize_t(value);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (size < 2 || size > INT_MAX / 2)
    {
        PyErr_SetString(PyExc_ValueError, "Table size must be between 2 and INT_MAX / 2.");
        return NULL;
    }

    if (TableStream_checkResize(self->owner.tablestream) < 0)
    {
        return NULL;
    }

    asig_status status = asig_data_table_resize(&self->dsp.storage, (size_t)size);
    if (Table_nativeStatus(status) < 0)
    {
        return NULL;
    }

    ParaTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Python type metadata for ParaTable_members. */
static PyMemberDef ParaTable_members[] =
{
    {"server", T_OBJECT_EX, offsetof(ParaTable, owner.server), READONLY, "Pyo server."},
    {"tablestream", T_OBJECT_EX, offsetof(ParaTable, owner.tablestream), READONLY, "Table stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for ParaTable_methods. */
static PyMethodDef ParaTable_methods[] =
{
    {"getServer", (PyCFunction)AsigTableOwner_getServer, METH_NOARGS, "Returns server object."},
    {"copy", (PyCFunction)AsigTableOwner_copy, METH_O, "Copy data from table given in argument."},
    {"copyData", (PyCFunction)AsigTableOwner_copyData, METH_VARARGS | METH_KEYWORDS, "Copy data from table given in argument."},
    {"rotate", (PyCFunction)AsigTableOwner_rotate, METH_VARARGS | METH_KEYWORDS, "Rotate table around position as argument."},
    {"setTable", (PyCFunction)AsigTableOwner_setTable, METH_O, "Sets the table content from a list of floats (must be the same size as the object size)."},
    {"getTable", (PyCFunction)AsigTableOwner_getTable, METH_NOARGS, "Returns a list of table samples."},
    {
        "getViewTable", (PyCFunction)AsigTableOwner_getViewTable, METH_VARARGS | METH_KEYWORDS, "Returns a list of pixel coordinates for drawing the table."
    }
    ,
    {"getTableStream", (PyCFunction)AsigTableOwner_getTableStream, METH_NOARGS, "Returns table stream object created by this table."},
    {"setData", (PyCFunction)AsigTableOwner_setData, METH_O, "Sets the table from samples in a text file."},
    {"normalize", (PyCFunction)AsigTableOwner_normalize, METH_VARARGS | METH_KEYWORDS, "Normalize table samples"},
    {"reset", (PyCFunction)AsigTableOwner_reset, METH_NOARGS, "Resets table samples to 0.0"},
    {"removeDC", (PyCFunction)AsigTableOwner_removeDC, METH_NOARGS, "Filter out DC offset from the table's data."},
    {"reverse", (PyCFunction)AsigTableOwner_reverse, METH_NOARGS, "Reverse the table's data."},
    {"invert", (PyCFunction)AsigTableOwner_invert, METH_NOARGS, "Reverse the table's data in amplitude."},
    {"rectify", (PyCFunction)AsigTableOwner_rectify, METH_NOARGS, "Positive rectification of the table's data."},
    {"bipolarGain", (PyCFunction)AsigTableOwner_bipolarGain, METH_VARARGS | METH_KEYWORDS, "Apply different amp values to positive and negative samples."},
    {"lowpass", (PyCFunction)AsigTableOwner_lowpass, METH_VARARGS | METH_KEYWORDS, "Apply a one-pole lowpass filter on table's samples."},
    {"fadein", (PyCFunction)AsigTableOwner_fadein, METH_VARARGS | METH_KEYWORDS, "Apply a gradual increase in the level of the table's samples."},
    {"fadeout", (PyCFunction)AsigTableOwner_fadeout, METH_VARARGS | METH_KEYWORDS, "Apply a gradual decrease in the level of the table's samples."},
    {"pow", (PyCFunction)AsigTableOwner_pow, METH_VARARGS | METH_KEYWORDS, "Apply a power function on each sample in the table."},
    {"setSize", (PyCFunction)ParaTable_setSize, METH_O, "Sets the size of the table in samples"},
    {"getSize", (PyCFunction)AsigTableOwner_getSize, METH_NOARGS, "Return the size of the table in samples"},
    {"getRate", (PyCFunction)AsigTableOwner_getRate, METH_NOARGS, "Return the frequency (in cps) that reads the table without pitch transposition."},
    {"put", (PyCFunction)AsigTableOwner_put, METH_VARARGS | METH_KEYWORDS, "Puts a value at specified position in the table."},
    {"get", (PyCFunction)AsigTableOwner_get, METH_VARARGS | METH_KEYWORDS, "Gets the value at specified position in the table."},
    {"add", (PyCFunction)AsigTableOwner_add, METH_O, "Performs table addition."},
    {"sub", (PyCFunction)AsigTableOwner_sub, METH_O, "Performs table substraction."},
    {"mul", (PyCFunction)AsigTableOwner_mul, METH_O, "Performs table multiplication."},
    {"div", (PyCFunction)AsigTableOwner_div, METH_O, "Performs table division."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for ParaTableType_slots. */
static PyType_Slot ParaTableType_slots[] =
{
    {Py_tp_dealloc, ParaTable_dealloc},
    {Py_tp_doc, "ParaTable objects. Generates a parabola table."},
    {Py_tp_traverse, ParaTable_traverse},
    {Py_tp_clear, ParaTable_clear},
    {Py_tp_methods, ParaTable_methods},
    {Py_tp_members, ParaTable_members},
    {Py_tp_new, ParaTable_new},
    {0, NULL}
};

/* Python type metadata for ParaTableType_spec. */
static PyType_Spec ParaTableType_spec =
{
    "_pyo.ParaTable_base",
    sizeof(ParaTable),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    ParaTableType_slots
};

PyTypeObject *
PyoCreateParaTableType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ParaTableType_spec, NULL);
}

static int Table_validatePoints(PyObject *points, T_SIZE_T size)
{
    if (size < 1 || size > PY_SSIZE_T_MAX / (Py_ssize_t)sizeof(MYFLT) - 1)
    {
        PyErr_SetString(PyExc_ValueError, "Invalid point-based table size.");
        return -1;
    }

    size_t count;
    asig_table_point *converted = Table_parsePoints(points, (size_t)size, &count);
    if (!converted)
    {
        return -1;
    }

    PyMem_Free(converted);

    return 0;
}

/***********************/
/* LinTable structure */
/***********************/
/* Python ownership adapter for LinTable. */
typedef struct
{
    AsigTableOwner owner;
    asig_lin_table dsp;
    PyObject *pointslist;
} LinTable;

static void LinTable_generate(LinTable *self)
{
    size_t count;
    asig_table_point *points = Table_parsePoints(self->pointslist, self->dsp.storage.table.size, &count);
    if (!points)
    {
        return;
    }

    Table_nativeStatus(asig_lin_table_generate(&self->dsp, points, count));
    PyMem_Free(points);
}

static int LinTable_traverse(LinTable *self, visitproc visit, void *arg)
{
    Py_VISIT(self->owner.server);
    Py_VISIT(self->owner.tablestream);
    Py_VISIT(self->pointslist);

    return 0;
}

static int LinTable_clear(LinTable *self)
{
    AsigTableOwner_detach(&self->owner);
    asig_lin_table_destroy(&self->dsp);
    Py_CLEAR(self->pointslist);

    return 0;
}

static void LinTable_dealloc(LinTable *self)
{
    pyo_GC_UNTRACK(self);
    LinTable_clear(self);
    Py_TYPE(self)->tp_free((PyObject*)self);
}

static PyObject *LinTable_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    Py_ssize_t size;

    PyObject *pointslist = NULL;
    LinTable *self;
    self = (LinTable *)type->tp_alloc(type, 0);
    if (self == NULL)
    {
        return NULL;
    }

    self->pointslist = PyList_New(0);
    size = 8192;

    static char *kwlist[] = {"list", "size", NULL};

    if (! PyArg_ParseTupleAndKeywords(args, kwds, "|On", kwlist, &pointslist, &size))
    {
        Py_DECREF(self);
        return NULL;
    }

    if (pointslist)
    {
        Py_INCREF(pointslist);
        Py_DECREF(self->pointslist);
        self->pointslist = pointslist;
    }
    else
    {
        PyList_Append(self->pointslist, PyTuple_Pack(2, PyLong_FromLong(0), PyFloat_FromDouble(0.)));
        PyList_Append(self->pointslist, PyTuple_Pack(2, PyLong_FromLong(size), PyFloat_FromDouble(1.)));
    }

    if (Table_validatePoints(self->pointslist, size) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    double sampling_rate = asig_server_get_sample_rate(&((Server *)PyServer_get_server())->dsp);
    if (Table_nativeStatus(asig_lin_table_init(&self->dsp, (size_t)size, sampling_rate, NULL)) < 0 ||
        AsigTableOwner_bind(&self->owner, &self->dsp.storage) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->owner.minimum_size = 2;
    self->owner.maximum_size = INT_MAX / 2;

    LinTable_generate(self);
    if (PyErr_Occurred())
    {
        Py_DECREF(self);
        return NULL;
    }

    return (PyObject *)self;
}

static PyObject *LinTable_setSize(LinTable *self, PyObject *value)
{
    Py_ssize_t size = PyLong_AsSsize_t(value);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (size < 2 || size > INT_MAX / 2)
    {
        PyErr_SetString(PyExc_ValueError, "Table size must be between 2 and INT_MAX / 2.");
        return NULL;
    }

    if (TableStream_checkResize(self->owner.tablestream) < 0)
    {
        return NULL;
    }

    size_t count = (size_t)PyList_GET_SIZE(self->pointslist);
    PyObject *points = PyList_New((Py_ssize_t)count);
    if (!points)
    {
        return NULL;
    }

    PyObject *source_points = PyList_GetSlice(self->pointslist, 0, (Py_ssize_t)count);
    if (!source_points || Table_validatePoints(source_points, self->dsp.storage.table.size) < 0)
    {
        Py_XDECREF(source_points);
        Py_DECREF(points);
        return NULL;
    }

    MYFLT factor = (MYFLT)size / self->dsp.storage.table.size;
    for (size_t i = 0; i < count; i++)
    {
        PyObject *point = PyList_GET_ITEM(source_points, (Py_ssize_t)i);
        PyObject *position = PyNumber_Long(PyTuple_GET_ITEM(point, 0));
        if (!position)
        {
            Py_DECREF(source_points);
            Py_DECREF(points);
            return NULL;
        }

        Py_ssize_t index = PyLong_AsSsize_t(position);
        Py_DECREF(position);
        PyObject *replacement = Py_BuildValue("(nO)", (Py_ssize_t)(index *factor), PyTuple_GET_ITEM(point, 1));
        if (!replacement)
        {
            Py_DECREF(source_points);
            Py_DECREF(points);
            return NULL;
        }

        PyList_SET_ITEM(points, (Py_ssize_t)i, replacement);
    }

    Py_DECREF(source_points);

    if (Table_validatePoints(points, (size_t)size) < 0)
    {
        Py_DECREF(points);
        return NULL;
    }

    asig_status status = asig_data_table_resize(&self->dsp.storage, (size_t)size);
    if (Table_nativeStatus(status) < 0)
    {
        Py_DECREF(points);
        return NULL;
    }

    Py_SETREF(self->pointslist, points);
    LinTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *
LinTable_getPoints(LinTable *self)
{
    Py_INCREF(self->pointslist);

    return self->pointslist;
};

static PyObject *
LinTable_replace(LinTable *self, PyObject *value)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete the list attribute.");
        return PyLong_FromLong(-1);
    }

    if (! PyList_Check(value))
    {
        PyErr_SetString(PyExc_TypeError, "The amplitude list attribute value must be a list of tuples.");
        return PyLong_FromLong(-1);
    }

    if (Table_validatePoints(value, self->dsp.storage.table.size) < 0)
    {
        return NULL;
    }

    Py_INCREF(value);
    Py_DECREF(self->pointslist);
    self->pointslist = value;

    LinTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Python type metadata for LinTable_members. */
static PyMemberDef LinTable_members[] =
{
    {"server", T_OBJECT_EX, offsetof(LinTable, owner.server), READONLY, "Pyo server."},
    {"tablestream", T_OBJECT_EX, offsetof(LinTable, owner.tablestream), READONLY, "Table stream object."},
    {"pointslist", T_OBJECT_EX, offsetof(LinTable, pointslist), READONLY, "Harmonics amplitude values."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for LinTable_methods. */
static PyMethodDef LinTable_methods[] =
{
    {"getServer", (PyCFunction)AsigTableOwner_getServer, METH_NOARGS, "Returns server object."},
    {"copy", (PyCFunction)AsigTableOwner_copy, METH_O, "Copy data from table given in argument."},
    {"copyData", (PyCFunction)AsigTableOwner_copyData, METH_VARARGS | METH_KEYWORDS, "Copy data from table given in argument."},
    {"rotate", (PyCFunction)AsigTableOwner_rotate, METH_VARARGS | METH_KEYWORDS, "Rotate table around position as argument."},
    {"setTable", (PyCFunction)AsigTableOwner_setTable, METH_O, "Sets the table content from a list of floats (must be the same size as the object size)."},
    {"getTable", (PyCFunction)AsigTableOwner_getTable, METH_NOARGS, "Returns a list of table samples."},
    {
        "getViewTable", (PyCFunction)AsigTableOwner_getViewTable, METH_VARARGS | METH_KEYWORDS, "Returns a list of pixel coordinates for drawing the table."
    }
    ,
    {"getTableStream", (PyCFunction)AsigTableOwner_getTableStream, METH_NOARGS, "Returns table stream object created by this table."},
    {"setData", (PyCFunction)AsigTableOwner_setData, METH_O, "Sets the table from samples in a text file."},
    {"normalize", (PyCFunction)AsigTableOwner_normalize, METH_VARARGS | METH_KEYWORDS, "Normalize table samples"},
    {"reset", (PyCFunction)AsigTableOwner_reset, METH_NOARGS, "Resets table samples to 0.0"},
    {"removeDC", (PyCFunction)AsigTableOwner_removeDC, METH_NOARGS, "Filter out DC offset from the table's data."},
    {"reverse", (PyCFunction)AsigTableOwner_reverse, METH_NOARGS, "Reverse the table's data."},
    {"invert", (PyCFunction)AsigTableOwner_invert, METH_NOARGS, "Reverse the table's data in amplitude."},
    {"rectify", (PyCFunction)AsigTableOwner_rectify, METH_NOARGS, "Positive rectification of the table's data."},
    {"bipolarGain", (PyCFunction)AsigTableOwner_bipolarGain, METH_VARARGS | METH_KEYWORDS, "Apply different amp values to positive and negative samples."},
    {"lowpass", (PyCFunction)AsigTableOwner_lowpass, METH_VARARGS | METH_KEYWORDS, "Apply a one-pole lowpass filter on table's samples."},
    {"fadein", (PyCFunction)AsigTableOwner_fadein, METH_VARARGS | METH_KEYWORDS, "Apply a gradual increase in the level of the table's samples."},
    {"fadeout", (PyCFunction)AsigTableOwner_fadeout, METH_VARARGS | METH_KEYWORDS, "Apply a gradual decrease in the level of the table's samples."},
    {"pow", (PyCFunction)AsigTableOwner_pow, METH_VARARGS | METH_KEYWORDS, "Apply a power function on each sample in the table."},
    {"setSize", (PyCFunction)LinTable_setSize, METH_O, "Sets the size of the table in samples"},
    {"getSize", (PyCFunction)AsigTableOwner_getSize, METH_NOARGS, "Return the size of the table in samples"},
    {"getRate", (PyCFunction)AsigTableOwner_getRate, METH_NOARGS, "Return the frequency (in cps) that reads the table without pitch transposition."},
    {"put", (PyCFunction)AsigTableOwner_put, METH_VARARGS | METH_KEYWORDS, "Puts a value at specified position in the table."},
    {"get", (PyCFunction)AsigTableOwner_get, METH_VARARGS | METH_KEYWORDS, "Gets the value at specified position in the table."},
    {"getPoints", (PyCFunction)LinTable_getPoints, METH_NOARGS, "Return the list of points."},
    {"replace", (PyCFunction)LinTable_replace, METH_O, "Sets the harmonics amplitude list and generates a new waveform table."},
    {"add", (PyCFunction)AsigTableOwner_add, METH_O, "Performs table addition."},
    {"sub", (PyCFunction)AsigTableOwner_sub, METH_O, "Performs table substraction."},
    {"mul", (PyCFunction)AsigTableOwner_mul, METH_O, "Performs table multiplication."},
    {"div", (PyCFunction)AsigTableOwner_div, METH_O, "Performs table division."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for LinTableType_slots. */
static PyType_Slot LinTableType_slots[] =
{
    {Py_tp_dealloc, LinTable_dealloc},
    {Py_tp_doc, "LinTable objects. Generates a table filled with one or more straight lines."},
    {Py_tp_traverse, LinTable_traverse},
    {Py_tp_clear, LinTable_clear},
    {Py_tp_methods, LinTable_methods},
    {Py_tp_members, LinTable_members},
    {Py_tp_new, LinTable_new},
    {0, NULL}
};

/* Python type metadata for LinTableType_spec. */
static PyType_Spec LinTableType_spec =
{
    "_pyo.LinTable_base",
    sizeof(LinTable),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    LinTableType_slots
};

PyTypeObject *
PyoCreateLinTableType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &LinTableType_spec, NULL);
}

/***********************/
/* LogTable structure */
/***********************/
/* Python ownership adapter for LogTable. */
typedef struct
{
    AsigTableOwner owner;
    asig_log_table dsp;
    PyObject *pointslist;
} LogTable;

static void LogTable_generate(LogTable *self)
{
    size_t count;
    asig_table_point *points = Table_parsePoints(self->pointslist, self->dsp.storage.table.size, &count);
    if (!points)
    {
        return;
    }

    Table_nativeStatus(asig_log_table_generate(&self->dsp, points, count));
    PyMem_Free(points);
}

static int LogTable_traverse(LogTable *self, visitproc visit, void *arg)
{
    Py_VISIT(self->owner.server);
    Py_VISIT(self->owner.tablestream);
    Py_VISIT(self->pointslist);

    return 0;
}

static int LogTable_clear(LogTable *self)
{
    AsigTableOwner_detach(&self->owner);
    asig_log_table_destroy(&self->dsp);
    Py_CLEAR(self->pointslist);

    return 0;
}

static void LogTable_dealloc(LogTable *self)
{
    pyo_GC_UNTRACK(self);
    LogTable_clear(self);
    Py_TYPE(self)->tp_free((PyObject*)self);
}

static PyObject *LogTable_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    Py_ssize_t size;

    PyObject *pointslist = NULL;
    LogTable *self;
    self = (LogTable *)type->tp_alloc(type, 0);
    if (self == NULL)
    {
        return NULL;
    }

    self->pointslist = PyList_New(0);
    size = 8192;

    static char *kwlist[] = {"list", "size", NULL};

    if (! PyArg_ParseTupleAndKeywords(args, kwds, "|On", kwlist, &pointslist, &size))
    {
        Py_DECREF(self);
        return NULL;
    }

    if (pointslist)
    {
        Py_INCREF(pointslist);
        Py_DECREF(self->pointslist);
        self->pointslist = pointslist;
    }
    else
    {
        PyList_Append(self->pointslist, PyTuple_Pack(2, PyLong_FromLong(0), PyFloat_FromDouble(0.)));
        PyList_Append(self->pointslist, PyTuple_Pack(2, PyLong_FromLong(size), PyFloat_FromDouble(1.)));
    }

    if (Table_validatePoints(self->pointslist, size) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    double sampling_rate = asig_server_get_sample_rate(&((Server *)PyServer_get_server())->dsp);
    if (Table_nativeStatus(asig_log_table_init(&self->dsp, (size_t)size, sampling_rate, NULL)) < 0 ||
        AsigTableOwner_bind(&self->owner, &self->dsp.storage) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->owner.minimum_size = 2;
    self->owner.maximum_size = INT_MAX / 2;

    LogTable_generate(self);
    if (PyErr_Occurred())
    {
        Py_DECREF(self);
        return NULL;
    }

    return (PyObject *)self;
}

static PyObject *LogTable_setSize(LogTable *self, PyObject *value)
{
    Py_ssize_t size = PyLong_AsSsize_t(value);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (size < 2 || size > INT_MAX / 2)
    {
        PyErr_SetString(PyExc_ValueError, "Table size must be between 2 and INT_MAX / 2.");
        return NULL;
    }

    if (TableStream_checkResize(self->owner.tablestream) < 0)
    {
        return NULL;
    }

    size_t count = (size_t)PyList_GET_SIZE(self->pointslist);
    PyObject *points = PyList_New((Py_ssize_t)count);
    if (!points)
    {
        return NULL;
    }

    PyObject *source_points = PyList_GetSlice(self->pointslist, 0, (Py_ssize_t)count);
    if (!source_points || Table_validatePoints(source_points, self->dsp.storage.table.size) < 0)
    {
        Py_XDECREF(source_points);
        Py_DECREF(points);
        return NULL;
    }

    MYFLT factor = (MYFLT)size / self->dsp.storage.table.size;
    for (size_t i = 0; i < count; i++)
    {
        PyObject *point = PyList_GET_ITEM(source_points, (Py_ssize_t)i);
        PyObject *position = PyNumber_Long(PyTuple_GET_ITEM(point, 0));
        if (!position)
        {
            Py_DECREF(source_points);
            Py_DECREF(points);
            return NULL;
        }

        Py_ssize_t index = PyLong_AsSsize_t(position);
        Py_DECREF(position);
        PyObject *replacement = Py_BuildValue("(nO)", (Py_ssize_t)(index *factor), PyTuple_GET_ITEM(point, 1));
        if (!replacement)
        {
            Py_DECREF(source_points);
            Py_DECREF(points);
            return NULL;
        }

        PyList_SET_ITEM(points, (Py_ssize_t)i, replacement);
    }

    Py_DECREF(source_points);

    if (Table_validatePoints(points, (size_t)size) < 0)
    {
        Py_DECREF(points);
        return NULL;
    }

    asig_status status = asig_data_table_resize(&self->dsp.storage, (size_t)size);
    if (Table_nativeStatus(status) < 0)
    {
        Py_DECREF(points);
        return NULL;
    }

    Py_SETREF(self->pointslist, points);
    LogTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *
LogTable_getPoints(LogTable *self)
{
    Py_INCREF(self->pointslist);

    return self->pointslist;
};

static PyObject *
LogTable_replace(LogTable *self, PyObject *value)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete the list attribute.");
        return PyLong_FromLong(-1);
    }

    if (! PyList_Check(value))
    {
        PyErr_SetString(PyExc_TypeError, "The amplitude list attribute value must be a list of tuples.");
        return PyLong_FromLong(-1);
    }

    if (Table_validatePoints(value, self->dsp.storage.table.size) < 0)
    {
        return NULL;
    }

    Py_INCREF(value);
    Py_DECREF(self->pointslist);
    self->pointslist = value;

    LogTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Python type metadata for LogTable_members. */
static PyMemberDef LogTable_members[] =
{
    {"server", T_OBJECT_EX, offsetof(LogTable, owner.server), READONLY, "Pyo server."},
    {"tablestream", T_OBJECT_EX, offsetof(LogTable, owner.tablestream), READONLY, "Table stream object."},
    {"pointslist", T_OBJECT_EX, offsetof(LogTable, pointslist), READONLY, "Harmonics amplitude values."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for LogTable_methods. */
static PyMethodDef LogTable_methods[] =
{
    {"getServer", (PyCFunction)AsigTableOwner_getServer, METH_NOARGS, "Returns server object."},
    {"copy", (PyCFunction)AsigTableOwner_copy, METH_O, "Copy data from table given in argument."},
    {"copyData", (PyCFunction)AsigTableOwner_copyData, METH_VARARGS | METH_KEYWORDS, "Copy data from table given in argument."},
    {"rotate", (PyCFunction)AsigTableOwner_rotate, METH_VARARGS | METH_KEYWORDS, "Rotate table around position as argument."},
    {"setTable", (PyCFunction)AsigTableOwner_setTable, METH_O, "Sets the table content from a list of floats (must be the same size as the object size)."},
    {"getTable", (PyCFunction)AsigTableOwner_getTable, METH_NOARGS, "Returns a list of table samples."},
    {
        "getViewTable", (PyCFunction)AsigTableOwner_getViewTable, METH_VARARGS | METH_KEYWORDS, "Returns a list of pixel coordinates for drawing the table."
    }
    ,
    {"getTableStream", (PyCFunction)AsigTableOwner_getTableStream, METH_NOARGS, "Returns table stream object created by this table."},
    {"setData", (PyCFunction)AsigTableOwner_setData, METH_O, "Sets the table from samples in a text file."},
    {"normalize", (PyCFunction)AsigTableOwner_normalize, METH_VARARGS | METH_KEYWORDS, "Normalize table samples"},
    {"reset", (PyCFunction)AsigTableOwner_reset, METH_NOARGS, "Resets table samples to 0.0"},
    {"removeDC", (PyCFunction)AsigTableOwner_removeDC, METH_NOARGS, "Filter out DC offset from the table's data."},
    {"reverse", (PyCFunction)AsigTableOwner_reverse, METH_NOARGS, "Reverse the table's data."},
    {"invert", (PyCFunction)AsigTableOwner_invert, METH_NOARGS, "Reverse the table's data in amplitude."},
    {"rectify", (PyCFunction)AsigTableOwner_rectify, METH_NOARGS, "Positive rectification of the table's data."},
    {"bipolarGain", (PyCFunction)AsigTableOwner_bipolarGain, METH_VARARGS | METH_KEYWORDS, "Apply different amp values to positive and negative samples."},
    {"lowpass", (PyCFunction)AsigTableOwner_lowpass, METH_VARARGS | METH_KEYWORDS, "Apply a one-pole lowpass filter on table's samples."},
    {"fadein", (PyCFunction)AsigTableOwner_fadein, METH_VARARGS | METH_KEYWORDS, "Apply a gradual increase in the level of the table's samples."},
    {"fadeout", (PyCFunction)AsigTableOwner_fadeout, METH_VARARGS | METH_KEYWORDS, "Apply a gradual decrease in the level of the table's samples."},
    {"pow", (PyCFunction)AsigTableOwner_pow, METH_VARARGS | METH_KEYWORDS, "Apply a power function on each sample in the table."},
    {"setSize", (PyCFunction)LogTable_setSize, METH_O, "Sets the size of the table in samples"},
    {"getSize", (PyCFunction)AsigTableOwner_getSize, METH_NOARGS, "Return the size of the table in samples"},
    {"getRate", (PyCFunction)AsigTableOwner_getRate, METH_NOARGS, "Return the frequency (in cps) that reads the table without pitch transposition."},
    {"put", (PyCFunction)AsigTableOwner_put, METH_VARARGS | METH_KEYWORDS, "Puts a value at specified position in the table."},
    {"get", (PyCFunction)AsigTableOwner_get, METH_VARARGS | METH_KEYWORDS, "Gets the value at specified position in the table."},
    {"getPoints", (PyCFunction)LogTable_getPoints, METH_NOARGS, "Return the list of points."},
    {"replace", (PyCFunction)LogTable_replace, METH_O, "Sets the harmonics amplitude list and generates a new waveform table."},
    {"add", (PyCFunction)AsigTableOwner_add, METH_O, "Performs table addition."},
    {"sub", (PyCFunction)AsigTableOwner_sub, METH_O, "Performs table substraction."},
    {"mul", (PyCFunction)AsigTableOwner_mul, METH_O, "Performs table multiplication."},
    {"div", (PyCFunction)AsigTableOwner_div, METH_O, "Performs table division."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for LogTableType_slots. */
static PyType_Slot LogTableType_slots[] =
{
    {Py_tp_dealloc, LogTable_dealloc},
    {Py_tp_doc, "LogTable objects. Generates a table filled with one or more logarothmic lines."},
    {Py_tp_traverse, LogTable_traverse},
    {Py_tp_clear, LogTable_clear},
    {Py_tp_methods, LogTable_methods},
    {Py_tp_members, LogTable_members},
    {Py_tp_new, LogTable_new},
    {0, NULL}
};

/* Python type metadata for LogTableType_spec. */
static PyType_Spec LogTableType_spec =
{
    "_pyo.LogTable_base",
    sizeof(LogTable),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    LogTableType_slots
};

PyTypeObject *
PyoCreateLogTableType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &LogTableType_spec, NULL);
}

/***********************/
/* CosTable structure */
/***********************/
/* Python ownership adapter for CosTable. */
typedef struct
{
    AsigTableOwner owner;
    asig_cos_table dsp;
    PyObject *pointslist;
} CosTable;

static void CosTable_generate(CosTable *self)
{
    size_t count;
    asig_table_point *points = Table_parsePoints(self->pointslist, self->dsp.storage.table.size, &count);
    if (!points)
    {
        return;
    }

    Table_nativeStatus(asig_cos_table_generate(&self->dsp, points, count));
    PyMem_Free(points);
}

static int CosTable_traverse(CosTable *self, visitproc visit, void *arg)
{
    Py_VISIT(self->owner.server);
    Py_VISIT(self->owner.tablestream);
    Py_VISIT(self->pointslist);

    return 0;
}

static int CosTable_clear(CosTable *self)
{
    AsigTableOwner_detach(&self->owner);
    asig_cos_table_destroy(&self->dsp);
    Py_CLEAR(self->pointslist);

    return 0;
}

static void CosTable_dealloc(CosTable *self)
{
    pyo_GC_UNTRACK(self);
    CosTable_clear(self);
    Py_TYPE(self)->tp_free((PyObject*)self);
}

static PyObject *CosTable_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    Py_ssize_t size;

    PyObject *pointslist = NULL;
    CosTable *self;
    self = (CosTable *)type->tp_alloc(type, 0);
    if (self == NULL)
    {
        return NULL;
    }

    self->pointslist = PyList_New(0);
    size = 8192;

    static char *kwlist[] = {"list", "size", NULL};

    if (! PyArg_ParseTupleAndKeywords(args, kwds, "|On", kwlist, &pointslist, &size))
    {
        Py_DECREF(self);
        return NULL;
    }

    if (pointslist)
    {
        Py_INCREF(pointslist);
        Py_DECREF(self->pointslist);
        self->pointslist = pointslist;
    }
    else
    {
        PyList_Append(self->pointslist, PyTuple_Pack(2, PyLong_FromLong(0), PyFloat_FromDouble(0.)));
        PyList_Append(self->pointslist, PyTuple_Pack(2, PyLong_FromLong(size), PyFloat_FromDouble(1.)));
    }

    if (Table_validatePoints(self->pointslist, size) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    double sampling_rate = asig_server_get_sample_rate(&((Server *)PyServer_get_server())->dsp);
    if (Table_nativeStatus(asig_cos_table_init(&self->dsp, (size_t)size, sampling_rate, NULL)) < 0 ||
        AsigTableOwner_bind(&self->owner, &self->dsp.storage) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->owner.minimum_size = 2;
    self->owner.maximum_size = INT_MAX / 2;

    CosTable_generate(self);
    if (PyErr_Occurred())
    {
        Py_DECREF(self);
        return NULL;
    }

    return (PyObject *)self;
}

static PyObject *CosTable_setSize(CosTable *self, PyObject *value)
{
    Py_ssize_t size = PyLong_AsSsize_t(value);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (size < 2 || size > INT_MAX / 2)
    {
        PyErr_SetString(PyExc_ValueError, "Table size must be between 2 and INT_MAX / 2.");
        return NULL;
    }

    if (TableStream_checkResize(self->owner.tablestream) < 0)
    {
        return NULL;
    }

    size_t count = (size_t)PyList_GET_SIZE(self->pointslist);
    PyObject *points = PyList_New((Py_ssize_t)count);
    if (!points)
    {
        return NULL;
    }

    PyObject *source_points = PyList_GetSlice(self->pointslist, 0, (Py_ssize_t)count);
    if (!source_points || Table_validatePoints(source_points, self->dsp.storage.table.size) < 0)
    {
        Py_XDECREF(source_points);
        Py_DECREF(points);
        return NULL;
    }

    MYFLT factor = (MYFLT)size / self->dsp.storage.table.size;
    for (size_t i = 0; i < count; i++)
    {
        PyObject *point = PyList_GET_ITEM(source_points, (Py_ssize_t)i);
        PyObject *position = PyNumber_Long(PyTuple_GET_ITEM(point, 0));
        if (!position)
        {
            Py_DECREF(source_points);
            Py_DECREF(points);
            return NULL;
        }

        Py_ssize_t index = PyLong_AsSsize_t(position);
        Py_DECREF(position);
        PyObject *replacement = Py_BuildValue("(nO)", (Py_ssize_t)(index *factor), PyTuple_GET_ITEM(point, 1));
        if (!replacement)
        {
            Py_DECREF(source_points);
            Py_DECREF(points);
            return NULL;
        }

        PyList_SET_ITEM(points, (Py_ssize_t)i, replacement);
    }

    Py_DECREF(source_points);

    if (Table_validatePoints(points, (size_t)size) < 0)
    {
        Py_DECREF(points);
        return NULL;
    }

    asig_status status = asig_data_table_resize(&self->dsp.storage, (size_t)size);
    if (Table_nativeStatus(status) < 0)
    {
        Py_DECREF(points);
        return NULL;
    }

    Py_SETREF(self->pointslist, points);
    CosTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *
CosTable_getPoints(CosTable *self)
{
    Py_INCREF(self->pointslist);

    return self->pointslist;
};

static PyObject *
CosTable_replace(CosTable *self, PyObject *value)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete the list attribute.");
        return PyLong_FromLong(-1);
    }

    if (! PyList_Check(value))
    {
        PyErr_SetString(PyExc_TypeError, "The amplitude list attribute value must be a list of tuples.");
        return PyLong_FromLong(-1);
    }

    if (Table_validatePoints(value, self->dsp.storage.table.size) < 0)
    {
        return NULL;
    }

    Py_INCREF(value);
    Py_DECREF(self->pointslist);
    self->pointslist = value;

    CosTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Python type metadata for CosTable_members. */
static PyMemberDef CosTable_members[] =
{
    {"server", T_OBJECT_EX, offsetof(CosTable, owner.server), READONLY, "Pyo server."},
    {"tablestream", T_OBJECT_EX, offsetof(CosTable, owner.tablestream), READONLY, "Table stream object."},
    {"pointslist", T_OBJECT_EX, offsetof(CosTable, pointslist), READONLY, "Harmonics amplitude values."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for CosTable_methods. */
static PyMethodDef CosTable_methods[] =
{
    {"getServer", (PyCFunction)AsigTableOwner_getServer, METH_NOARGS, "Returns server object."},
    {"copy", (PyCFunction)AsigTableOwner_copy, METH_O, "Copy data from table given in argument."},
    {"copyData", (PyCFunction)AsigTableOwner_copyData, METH_VARARGS | METH_KEYWORDS, "Copy data from table given in argument."},
    {"rotate", (PyCFunction)AsigTableOwner_rotate, METH_VARARGS | METH_KEYWORDS, "Rotate table around position as argument."},
    {"setTable", (PyCFunction)AsigTableOwner_setTable, METH_O, "Sets the table content from a list of floats (must be the same size as the object size)."},
    {"getTable", (PyCFunction)AsigTableOwner_getTable, METH_NOARGS, "Returns a list of table samples."},
    {
        "getViewTable", (PyCFunction)AsigTableOwner_getViewTable, METH_VARARGS | METH_KEYWORDS, "Returns a list of pixel coordinates for drawing the table."
    }
    ,
    {"getTableStream", (PyCFunction)AsigTableOwner_getTableStream, METH_NOARGS, "Returns table stream object created by this table."},
    {"setData", (PyCFunction)AsigTableOwner_setData, METH_O, "Sets the table from samples in a text file."},
    {"normalize", (PyCFunction)AsigTableOwner_normalize, METH_VARARGS | METH_KEYWORDS, "Normalize table samples"},
    {"reset", (PyCFunction)AsigTableOwner_reset, METH_NOARGS, "Resets table samples to 0.0"},
    {"removeDC", (PyCFunction)AsigTableOwner_removeDC, METH_NOARGS, "Filter out DC offset from the table's data."},
    {"reverse", (PyCFunction)AsigTableOwner_reverse, METH_NOARGS, "Reverse the table's data."},
    {"invert", (PyCFunction)AsigTableOwner_invert, METH_NOARGS, "Reverse the table's data in amplitude."},
    {"rectify", (PyCFunction)AsigTableOwner_rectify, METH_NOARGS, "Positive rectification of the table's data."},
    {"bipolarGain", (PyCFunction)AsigTableOwner_bipolarGain, METH_VARARGS | METH_KEYWORDS, "Apply different amp values to positive and negative samples."},
    {"lowpass", (PyCFunction)AsigTableOwner_lowpass, METH_VARARGS | METH_KEYWORDS, "Apply a one-pole lowpass filter on table's samples."},
    {"fadein", (PyCFunction)AsigTableOwner_fadein, METH_VARARGS | METH_KEYWORDS, "Apply a gradual increase in the level of the table's samples."},
    {"fadeout", (PyCFunction)AsigTableOwner_fadeout, METH_VARARGS | METH_KEYWORDS, "Apply a gradual decrease in the level of the table's samples."},
    {"pow", (PyCFunction)AsigTableOwner_pow, METH_VARARGS | METH_KEYWORDS, "Apply a power function on each sample in the table."},
    {"setSize", (PyCFunction)CosTable_setSize, METH_O, "Sets the size of the table in samples"},
    {"getSize", (PyCFunction)AsigTableOwner_getSize, METH_NOARGS, "Return the size of the table in samples"},
    {"getRate", (PyCFunction)AsigTableOwner_getRate, METH_NOARGS, "Return the frequency (in cps) that reads the table without pitch transposition."},
    {"put", (PyCFunction)AsigTableOwner_put, METH_VARARGS | METH_KEYWORDS, "Puts a value at specified position in the table."},
    {"get", (PyCFunction)AsigTableOwner_get, METH_VARARGS | METH_KEYWORDS, "Gets the value at specified position in the table."},
    {"getPoints", (PyCFunction)CosTable_getPoints, METH_NOARGS, "Return the list of points."},
    {"replace", (PyCFunction)CosTable_replace, METH_O, "Sets the harmonics amplitude list and generates a new waveform table."},
    {"add", (PyCFunction)AsigTableOwner_add, METH_O, "Performs table addition."},
    {"sub", (PyCFunction)AsigTableOwner_sub, METH_O, "Performs table substraction."},
    {"mul", (PyCFunction)AsigTableOwner_mul, METH_O, "Performs table multiplication."},
    {"div", (PyCFunction)AsigTableOwner_div, METH_O, "Performs table division."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for CosTableType_slots. */
static PyType_Slot CosTableType_slots[] =
{
    {Py_tp_dealloc, CosTable_dealloc},
    {Py_tp_doc, "CosTable objects. Generates a table filled with one or more straight lines."},
    {Py_tp_traverse, CosTable_traverse},
    {Py_tp_clear, CosTable_clear},
    {Py_tp_methods, CosTable_methods},
    {Py_tp_members, CosTable_members},
    {Py_tp_new, CosTable_new},
    {0, NULL}
};

/* Python type metadata for CosTableType_spec. */
static PyType_Spec CosTableType_spec =
{
    "_pyo.CosTable_base",
    sizeof(CosTable),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    CosTableType_slots
};

PyTypeObject *
PyoCreateCosTableType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &CosTableType_spec, NULL);
}

/***********************/
/* CosLogTable structure */
/***********************/
/* Python ownership adapter for CosLogTable. */
typedef struct
{
    AsigTableOwner owner;
    asig_cos_log_table dsp;
    PyObject *pointslist;
} CosLogTable;

static void CosLogTable_generate(CosLogTable *self)
{
    size_t count;
    asig_table_point *points = Table_parsePoints(self->pointslist, self->dsp.storage.table.size, &count);
    if (!points)
    {
        return;
    }

    Table_nativeStatus(asig_cos_log_table_generate(&self->dsp, points, count));
    PyMem_Free(points);
}

static int CosLogTable_traverse(CosLogTable *self, visitproc visit, void *arg)
{
    Py_VISIT(self->owner.server);
    Py_VISIT(self->owner.tablestream);
    Py_VISIT(self->pointslist);

    return 0;
}

static int CosLogTable_clear(CosLogTable *self)
{
    AsigTableOwner_detach(&self->owner);
    asig_cos_log_table_destroy(&self->dsp);
    Py_CLEAR(self->pointslist);

    return 0;
}

static void CosLogTable_dealloc(CosLogTable *self)
{
    pyo_GC_UNTRACK(self);
    CosLogTable_clear(self);
    Py_TYPE(self)->tp_free((PyObject*)self);
}

static PyObject *CosLogTable_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    Py_ssize_t size;

    PyObject *pointslist = NULL;
    CosLogTable *self;
    self = (CosLogTable *)type->tp_alloc(type, 0);
    if (self == NULL)
    {
        return NULL;
    }

    self->pointslist = PyList_New(0);
    size = 8192;

    static char *kwlist[] = {"list", "size", NULL};

    if (! PyArg_ParseTupleAndKeywords(args, kwds, "|On", kwlist, &pointslist, &size))
    {
        Py_DECREF(self);
        return NULL;
    }

    if (pointslist)
    {
        Py_INCREF(pointslist);
        Py_DECREF(self->pointslist);
        self->pointslist = pointslist;
    }
    else
    {
        PyList_Append(self->pointslist, PyTuple_Pack(2, PyLong_FromLong(0), PyFloat_FromDouble(0.)));
        PyList_Append(self->pointslist, PyTuple_Pack(2, PyLong_FromLong(size), PyFloat_FromDouble(1.)));
    }

    if (Table_validatePoints(self->pointslist, size) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    double sampling_rate = asig_server_get_sample_rate(&((Server *)PyServer_get_server())->dsp);
    if (Table_nativeStatus(asig_cos_log_table_init(&self->dsp, (size_t)size, sampling_rate, NULL)) < 0 ||
        AsigTableOwner_bind(&self->owner, &self->dsp.storage) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->owner.minimum_size = 2;
    self->owner.maximum_size = INT_MAX / 2;

    CosLogTable_generate(self);
    if (PyErr_Occurred())
    {
        Py_DECREF(self);
        return NULL;
    }

    return (PyObject *)self;
}

static PyObject *CosLogTable_setSize(CosLogTable *self, PyObject *value)
{
    Py_ssize_t size = PyLong_AsSsize_t(value);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (size < 2 || size > INT_MAX / 2)
    {
        PyErr_SetString(PyExc_ValueError, "Table size must be between 2 and INT_MAX / 2.");
        return NULL;
    }

    if (TableStream_checkResize(self->owner.tablestream) < 0)
    {
        return NULL;
    }

    size_t count = (size_t)PyList_GET_SIZE(self->pointslist);
    PyObject *points = PyList_New((Py_ssize_t)count);
    if (!points)
    {
        return NULL;
    }

    PyObject *source_points = PyList_GetSlice(self->pointslist, 0, (Py_ssize_t)count);
    if (!source_points || Table_validatePoints(source_points, self->dsp.storage.table.size) < 0)
    {
        Py_XDECREF(source_points);
        Py_DECREF(points);
        return NULL;
    }

    MYFLT factor = (MYFLT)size / self->dsp.storage.table.size;
    for (size_t i = 0; i < count; i++)
    {
        PyObject *point = PyList_GET_ITEM(source_points, (Py_ssize_t)i);
        PyObject *position = PyNumber_Long(PyTuple_GET_ITEM(point, 0));
        if (!position)
        {
            Py_DECREF(source_points);
            Py_DECREF(points);
            return NULL;
        }

        Py_ssize_t index = PyLong_AsSsize_t(position);
        Py_DECREF(position);
        PyObject *replacement = Py_BuildValue("(nO)", (Py_ssize_t)(index *factor), PyTuple_GET_ITEM(point, 1));
        if (!replacement)
        {
            Py_DECREF(source_points);
            Py_DECREF(points);
            return NULL;
        }

        PyList_SET_ITEM(points, (Py_ssize_t)i, replacement);
    }

    Py_DECREF(source_points);

    if (Table_validatePoints(points, (size_t)size) < 0)
    {
        Py_DECREF(points);
        return NULL;
    }

    asig_status status = asig_data_table_resize(&self->dsp.storage, (size_t)size);
    if (Table_nativeStatus(status) < 0)
    {
        Py_DECREF(points);
        return NULL;
    }

    Py_SETREF(self->pointslist, points);
    CosLogTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *
CosLogTable_getPoints(CosLogTable *self)
{
    Py_INCREF(self->pointslist);

    return self->pointslist;
};

static PyObject *
CosLogTable_replace(CosLogTable *self, PyObject *value)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete the list attribute.");
        return PyLong_FromLong(-1);
    }

    if (! PyList_Check(value))
    {
        PyErr_SetString(PyExc_TypeError, "The amplitude list attribute value must be a list of tuples.");
        return PyLong_FromLong(-1);
    }

    if (Table_validatePoints(value, self->dsp.storage.table.size) < 0)
    {
        return NULL;
    }

    Py_INCREF(value);
    Py_DECREF(self->pointslist);
    self->pointslist = value;

    CosLogTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Python type metadata for CosLogTable_members. */
static PyMemberDef CosLogTable_members[] =
{
    {"server", T_OBJECT_EX, offsetof(CosLogTable, owner.server), READONLY, "Pyo server."},
    {"tablestream", T_OBJECT_EX, offsetof(CosLogTable, owner.tablestream), READONLY, "Table stream object."},
    {"pointslist", T_OBJECT_EX, offsetof(CosLogTable, pointslist), READONLY, "Harmonics amplitude values."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for CosLogTable_methods. */
static PyMethodDef CosLogTable_methods[] =
{
    {"getServer", (PyCFunction)AsigTableOwner_getServer, METH_NOARGS, "Returns server object."},
    {"copy", (PyCFunction)AsigTableOwner_copy, METH_O, "Copy data from table given in argument."},
    {"copyData", (PyCFunction)AsigTableOwner_copyData, METH_VARARGS | METH_KEYWORDS, "Copy data from table given in argument."},
    {"rotate", (PyCFunction)AsigTableOwner_rotate, METH_VARARGS | METH_KEYWORDS, "Rotate table around position as argument."},
    {"setTable", (PyCFunction)AsigTableOwner_setTable, METH_O, "Sets the table content from a list of floats (must be the same size as the object size)."},
    {"getTable", (PyCFunction)AsigTableOwner_getTable, METH_NOARGS, "Returns a list of table samples."},
    {
        "getViewTable", (PyCFunction)AsigTableOwner_getViewTable, METH_VARARGS | METH_KEYWORDS, "Returns a list of pixel coordinates for drawing the table."
    }
    ,
    {"getTableStream", (PyCFunction)AsigTableOwner_getTableStream, METH_NOARGS, "Returns table stream object created by this table."},
    {"setData", (PyCFunction)AsigTableOwner_setData, METH_O, "Sets the table from samples in a text file."},
    {"normalize", (PyCFunction)AsigTableOwner_normalize, METH_VARARGS | METH_KEYWORDS, "Normalize table samples"},
    {"reset", (PyCFunction)AsigTableOwner_reset, METH_NOARGS, "Resets table samples to 0.0"},
    {"removeDC", (PyCFunction)AsigTableOwner_removeDC, METH_NOARGS, "Filter out DC offset from the table's data."},
    {"reverse", (PyCFunction)AsigTableOwner_reverse, METH_NOARGS, "Reverse the table's data."},
    {"invert", (PyCFunction)AsigTableOwner_invert, METH_NOARGS, "Reverse the table's data in amplitude."},
    {"rectify", (PyCFunction)AsigTableOwner_rectify, METH_NOARGS, "Positive rectification of the table's data."},
    {"bipolarGain", (PyCFunction)AsigTableOwner_bipolarGain, METH_VARARGS | METH_KEYWORDS, "Apply different amp values to positive and negative samples."},
    {"lowpass", (PyCFunction)AsigTableOwner_lowpass, METH_VARARGS | METH_KEYWORDS, "Apply a one-pole lowpass filter on table's samples."},
    {"fadein", (PyCFunction)AsigTableOwner_fadein, METH_VARARGS | METH_KEYWORDS, "Apply a gradual increase in the level of the table's samples."},
    {"fadeout", (PyCFunction)AsigTableOwner_fadeout, METH_VARARGS | METH_KEYWORDS, "Apply a gradual decrease in the level of the table's samples."},
    {"pow", (PyCFunction)AsigTableOwner_pow, METH_VARARGS | METH_KEYWORDS, "Apply a power function on each sample in the table."},
    {"setSize", (PyCFunction)CosLogTable_setSize, METH_O, "Sets the size of the table in samples"},
    {"getSize", (PyCFunction)AsigTableOwner_getSize, METH_NOARGS, "Return the size of the table in samples"},
    {"getRate", (PyCFunction)AsigTableOwner_getRate, METH_NOARGS, "Return the frequency (in cps) that reads the table without pitch transposition."},
    {"put", (PyCFunction)AsigTableOwner_put, METH_VARARGS | METH_KEYWORDS, "Puts a value at specified position in the table."},
    {"get", (PyCFunction)AsigTableOwner_get, METH_VARARGS | METH_KEYWORDS, "Gets the value at specified position in the table."},
    {"getPoints", (PyCFunction)CosLogTable_getPoints, METH_NOARGS, "Return the list of points."},
    {"replace", (PyCFunction)CosLogTable_replace, METH_O, "Sets the harmonics amplitude list and generates a new waveform table."},
    {"add", (PyCFunction)AsigTableOwner_add, METH_O, "Performs table addition."},
    {"sub", (PyCFunction)AsigTableOwner_sub, METH_O, "Performs table substraction."},
    {"mul", (PyCFunction)AsigTableOwner_mul, METH_O, "Performs table multiplication."},
    {"div", (PyCFunction)AsigTableOwner_div, METH_O, "Performs table division."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for CosLogTableType_slots. */
static PyType_Slot CosLogTableType_slots[] =
{
    {Py_tp_dealloc, CosLogTable_dealloc},
    {Py_tp_doc, "CosLogTable objects. Generates a table filled with one or more Cosine-logarithmic lines."},
    {Py_tp_traverse, CosLogTable_traverse},
    {Py_tp_clear, CosLogTable_clear},
    {Py_tp_methods, CosLogTable_methods},
    {Py_tp_members, CosLogTable_members},
    {Py_tp_new, CosLogTable_new},
    {0, NULL}
};

/* Python type metadata for CosLogTableType_spec. */
static PyType_Spec CosLogTableType_spec =
{
    "_pyo.CosLogTable_base",
    sizeof(CosLogTable),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    CosLogTableType_slots
};

PyTypeObject *
PyoCreateCosLogTableType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &CosLogTableType_spec, NULL);
}

/***********************/
/* CurveTable structure */
/***********************/
/* Python ownership adapter for CurveTable. */
typedef struct
{
    AsigTableOwner owner;
    asig_curve_table dsp;
    PyObject *pointslist;
} CurveTable;

static void CurveTable_generate(CurveTable *self)
{
    size_t count;
    asig_table_point *points = Table_parsePoints(self->pointslist, self->dsp.storage.table.size, &count);
    if (!points)
    {
        return;
    }

    Table_nativeStatus(asig_curve_table_generate(&self->dsp, points, count));
    PyMem_Free(points);
}

static int CurveTable_traverse(CurveTable *self, visitproc visit, void *arg)
{
    Py_VISIT(self->owner.server);
    Py_VISIT(self->owner.tablestream);
    Py_VISIT(self->pointslist);

    return 0;
}

static int CurveTable_clear(CurveTable *self)
{
    AsigTableOwner_detach(&self->owner);
    asig_curve_table_destroy(&self->dsp);
    Py_CLEAR(self->pointslist);

    return 0;
}

static void CurveTable_dealloc(CurveTable *self)
{
    pyo_GC_UNTRACK(self);
    CurveTable_clear(self);
    Py_TYPE(self)->tp_free((PyObject*)self);
}

static PyObject *CurveTable_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    Py_ssize_t size;

    PyObject *pointslist = NULL;
    CurveTable *self;
    self = (CurveTable *)type->tp_alloc(type, 0);
    if (self == NULL)
    {
        return NULL;
    }

    self->pointslist = PyList_New(0);
    size = 8192;
    self->dsp.tension = 0.0;
    self->dsp.bias = 0.0;

    static char *kwlist[] = {"list", "tension", "bias", "size", NULL};

    if (! PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        TYPE__OFFN,
        kwlist,
        &pointslist,
        &self->dsp.tension,
        &self->dsp.bias,
        &size
    ))
    {
        Py_DECREF(self);
        return NULL;
    }

    if (pointslist)
    {
        Py_INCREF(pointslist);
        Py_DECREF(self->pointslist);
        self->pointslist = pointslist;
    }
    else
    {
        PyList_Append(self->pointslist, PyTuple_Pack(2, PyLong_FromLong(0), PyFloat_FromDouble(0.)));
        PyList_Append(self->pointslist, PyTuple_Pack(2, PyLong_FromLong(size), PyFloat_FromDouble(1.)));
    }

    if (Table_validatePoints(self->pointslist, size) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_curve_table controls = self->dsp;
    double sampling_rate = asig_server_get_sample_rate(&((Server *)PyServer_get_server())->dsp);
    if (Table_nativeStatus(asig_curve_table_init(&self->dsp, (size_t)size, sampling_rate, NULL)) < 0 ||
        AsigTableOwner_bind(&self->owner, &self->dsp.storage) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->dsp.tension = controls.tension;
    self->dsp.bias = controls.bias;

    self->owner.minimum_size = 2;
    self->owner.maximum_size = INT_MAX / 2;

    CurveTable_generate(self);
    if (PyErr_Occurred())
    {
        Py_DECREF(self);
        return NULL;
    }

    return (PyObject *)self;
}

static PyObject *
CurveTable_setTension(CurveTable *self, PyObject *value)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete the tension attribute.");
        return PyLong_FromLong(-1);
    }

    if (! PyNumber_Check(value))
    {
        PyErr_SetString(PyExc_TypeError, "The tension attribute value must be a float.");
        return PyLong_FromLong(-1);
    }

    self->dsp.tension = PyFloat_AsDouble(value);

    CurveTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *
CurveTable_setBias(CurveTable *self, PyObject *value)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete the bias attribute.");
        return PyLong_FromLong(-1);
    }

    if (! PyNumber_Check(value))
    {
        PyErr_SetString(PyExc_TypeError, "The bias attribute value must be a float.");
        return PyLong_FromLong(-1);
    }

    self->dsp.bias = PyFloat_AsDouble(value);

    CurveTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *CurveTable_setSize(CurveTable *self, PyObject *value)
{
    Py_ssize_t size = PyLong_AsSsize_t(value);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (size < 2 || size > INT_MAX / 2)
    {
        PyErr_SetString(PyExc_ValueError, "Table size must be between 2 and INT_MAX / 2.");
        return NULL;
    }

    if (TableStream_checkResize(self->owner.tablestream) < 0)
    {
        return NULL;
    }

    size_t count = (size_t)PyList_GET_SIZE(self->pointslist);
    PyObject *points = PyList_New((Py_ssize_t)count);
    if (!points)
    {
        return NULL;
    }

    PyObject *source_points = PyList_GetSlice(self->pointslist, 0, (Py_ssize_t)count);
    if (!source_points || Table_validatePoints(source_points, self->dsp.storage.table.size) < 0)
    {
        Py_XDECREF(source_points);
        Py_DECREF(points);
        return NULL;
    }

    MYFLT factor = (MYFLT)size / self->dsp.storage.table.size;
    for (size_t i = 0; i < count; i++)
    {
        PyObject *point = PyList_GET_ITEM(source_points, (Py_ssize_t)i);
        PyObject *position = PyNumber_Long(PyTuple_GET_ITEM(point, 0));
        if (!position)
        {
            Py_DECREF(source_points);
            Py_DECREF(points);
            return NULL;
        }

        Py_ssize_t index = PyLong_AsSsize_t(position);
        Py_DECREF(position);
        PyObject *replacement = Py_BuildValue("(nO)", (Py_ssize_t)(index *factor), PyTuple_GET_ITEM(point, 1));
        if (!replacement)
        {
            Py_DECREF(source_points);
            Py_DECREF(points);
            return NULL;
        }

        PyList_SET_ITEM(points, (Py_ssize_t)i, replacement);
    }

    Py_DECREF(source_points);

    if (Table_validatePoints(points, (size_t)size) < 0)
    {
        Py_DECREF(points);
        return NULL;
    }

    asig_status status = asig_data_table_resize(&self->dsp.storage, (size_t)size);
    if (Table_nativeStatus(status) < 0)
    {
        Py_DECREF(points);
        return NULL;
    }

    Py_SETREF(self->pointslist, points);
    CurveTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *
CurveTable_getPoints(CurveTable *self)
{
    Py_INCREF(self->pointslist);

    return self->pointslist;
};

static PyObject *
CurveTable_replace(CurveTable *self, PyObject *value)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete the list attribute.");
        return PyLong_FromLong(-1);
    }

    if (! PyList_Check(value))
    {
        PyErr_SetString(PyExc_TypeError, "The amplitude list attribute value must be a list of tuples.");
        return PyLong_FromLong(-1);
    }

    if (Table_validatePoints(value, self->dsp.storage.table.size) < 0)
    {
        return NULL;
    }

    Py_INCREF(value);
    Py_DECREF(self->pointslist);
    self->pointslist = value;

    CurveTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Python type metadata for CurveTable_members. */
static PyMemberDef CurveTable_members[] =
{
    {"server", T_OBJECT_EX, offsetof(CurveTable, owner.server), READONLY, "Pyo server."},
    {"tablestream", T_OBJECT_EX, offsetof(CurveTable, owner.tablestream), READONLY, "Table stream object."},
    {"pointslist", T_OBJECT_EX, offsetof(CurveTable, pointslist), READONLY, "Harmonics amplitude values."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for CurveTable_methods. */
static PyMethodDef CurveTable_methods[] =
{
    {"getServer", (PyCFunction)AsigTableOwner_getServer, METH_NOARGS, "Returns server object."},
    {"copy", (PyCFunction)AsigTableOwner_copy, METH_O, "Copy data from table given in argument."},
    {"copyData", (PyCFunction)AsigTableOwner_copyData, METH_VARARGS | METH_KEYWORDS, "Copy data from table given in argument."},
    {"rotate", (PyCFunction)AsigTableOwner_rotate, METH_VARARGS | METH_KEYWORDS, "Rotate table around position as argument."},
    {"setTable", (PyCFunction)AsigTableOwner_setTable, METH_O, "Sets the table content from a list of floats (must be the same size as the object size)."},
    {"getTable", (PyCFunction)AsigTableOwner_getTable, METH_NOARGS, "Returns a list of table samples."},
    {
        "getViewTable", (PyCFunction)AsigTableOwner_getViewTable, METH_VARARGS | METH_KEYWORDS, "Returns a list of pixel coordinates for drawing the table."
    }
    ,
    {"getTableStream", (PyCFunction)AsigTableOwner_getTableStream, METH_NOARGS, "Returns table stream object created by this table."},
    {"setData", (PyCFunction)AsigTableOwner_setData, METH_O, "Sets the table from samples in a text file."},
    {"setSize", (PyCFunction)CurveTable_setSize, METH_O, "Sets the size of the table in samples"},
    {"getSize", (PyCFunction)AsigTableOwner_getSize, METH_NOARGS, "Return the size of the table in samples"},
    {"getRate", (PyCFunction)AsigTableOwner_getRate, METH_NOARGS, "Return the frequency (in cps) that reads the table without pitch transposition."},
    {"put", (PyCFunction)AsigTableOwner_put, METH_VARARGS | METH_KEYWORDS, "Puts a value at specified position in the table."},
    {"get", (PyCFunction)AsigTableOwner_get, METH_VARARGS | METH_KEYWORDS, "Gets the value at specified position in the table."},
    {"getPoints", (PyCFunction)CurveTable_getPoints, METH_NOARGS, "Return the list of points."},
    {"setTension", (PyCFunction)CurveTable_setTension, METH_O, "Sets the curvature tension."},
    {"setBias", (PyCFunction)CurveTable_setBias, METH_O, "Sets the curve bias."},
    {"replace", (PyCFunction)CurveTable_replace, METH_O, "Sets the harmonics amplitude list and generates a new waveform table."},
    {"normalize", (PyCFunction)AsigTableOwner_normalize, METH_VARARGS | METH_KEYWORDS, "Normalize table between -1 and 1."},
    {"reset", (PyCFunction)AsigTableOwner_reset, METH_NOARGS, "Resets table samples to 0.0"},
    {"removeDC", (PyCFunction)AsigTableOwner_removeDC, METH_NOARGS, "Filter out DC offset from the table's data."},
    {"reverse", (PyCFunction)AsigTableOwner_reverse, METH_NOARGS, "Reverse the table's data."},
    {"invert", (PyCFunction)AsigTableOwner_invert, METH_NOARGS, "Reverse the table's data in amplitude."},
    {"rectify", (PyCFunction)AsigTableOwner_rectify, METH_NOARGS, "Positive rectification of the table's data."},
    {"bipolarGain", (PyCFunction)AsigTableOwner_bipolarGain, METH_VARARGS | METH_KEYWORDS, "Apply different amp values to positive and negative samples."},
    {"lowpass", (PyCFunction)AsigTableOwner_lowpass, METH_VARARGS | METH_KEYWORDS, "Apply a one-pole lowpass filter on table's samples."},
    {"fadein", (PyCFunction)AsigTableOwner_fadein, METH_VARARGS | METH_KEYWORDS, "Apply a gradual increase in the level of the table's samples."},
    {"fadeout", (PyCFunction)AsigTableOwner_fadeout, METH_VARARGS | METH_KEYWORDS, "Apply a gradual decrease in the level of the table's samples."},
    {"pow", (PyCFunction)AsigTableOwner_pow, METH_VARARGS | METH_KEYWORDS, "Apply a power function on each sample in the table."},
    {"add", (PyCFunction)AsigTableOwner_add, METH_O, "Performs table addition."},
    {"sub", (PyCFunction)AsigTableOwner_sub, METH_O, "Performs table substraction."},
    {"mul", (PyCFunction)AsigTableOwner_mul, METH_O, "Performs table multiplication."},
    {"div", (PyCFunction)AsigTableOwner_div, METH_O, "Performs table division."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for CurveTableType_slots. */
static PyType_Slot CurveTableType_slots[] =
{
    {Py_tp_dealloc, CurveTable_dealloc},
    {Py_tp_doc, "CurveTable objects. Generates a table filled with one or more straight lines."},
    {Py_tp_traverse, CurveTable_traverse},
    {Py_tp_clear, CurveTable_clear},
    {Py_tp_methods, CurveTable_methods},
    {Py_tp_members, CurveTable_members},
    {Py_tp_new, CurveTable_new},
    {0, NULL}
};

/* Python type metadata for CurveTableType_spec. */
static PyType_Spec CurveTableType_spec =
{
    "_pyo.CurveTable_base",
    sizeof(CurveTable),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    CurveTableType_slots
};

PyTypeObject *
PyoCreateCurveTableType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &CurveTableType_spec, NULL);
}

/***********************/
/* ExpTable structure */
/***********************/
/* Python ownership adapter for ExpTable. */
typedef struct
{
    AsigTableOwner owner;
    asig_exp_table dsp;
    PyObject *pointslist;
} ExpTable;

static void ExpTable_generate(ExpTable *self)
{
    size_t count;
    asig_table_point *points = Table_parsePoints(self->pointslist, self->dsp.storage.table.size, &count);
    if (!points)
    {
        return;
    }

    Table_nativeStatus(asig_exp_table_generate(&self->dsp, points, count));
    PyMem_Free(points);
}

static int ExpTable_traverse(ExpTable *self, visitproc visit, void *arg)
{
    Py_VISIT(self->owner.server);
    Py_VISIT(self->owner.tablestream);
    Py_VISIT(self->pointslist);

    return 0;
}

static int ExpTable_clear(ExpTable *self)
{
    AsigTableOwner_detach(&self->owner);
    asig_exp_table_destroy(&self->dsp);
    Py_CLEAR(self->pointslist);

    return 0;
}

static void ExpTable_dealloc(ExpTable *self)
{
    pyo_GC_UNTRACK(self);
    ExpTable_clear(self);
    Py_TYPE(self)->tp_free((PyObject*)self);
}

static PyObject *ExpTable_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    Py_ssize_t size;

    PyObject *pointslist = NULL;
    ExpTable *self;
    self = (ExpTable *)type->tp_alloc(type, 0);
    if (self == NULL)
    {
        return NULL;
    }

    self->pointslist = PyList_New(0);
    size = 8192;
    self->dsp.exp = 10.0;
    self->dsp.inverse = 1;

    static char *kwlist[] = {"list", "exp", "inverse", "size", NULL};

    if (! PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        TYPE__OFIN,
        kwlist,
        &pointslist,
        &self->dsp.exp,
        &self->dsp.inverse,
        &size
    ))
    {
        Py_DECREF(self);
        return NULL;
    }

    if (pointslist)
    {
        Py_INCREF(pointslist);
        Py_DECREF(self->pointslist);
        self->pointslist = pointslist;
    }
    else
    {
        PyList_Append(self->pointslist, PyTuple_Pack(2, PyLong_FromLong(0), PyFloat_FromDouble(0.)));
        PyList_Append(self->pointslist, PyTuple_Pack(2, PyLong_FromLong(size), PyFloat_FromDouble(1.)));
    }

    if (Table_validatePoints(self->pointslist, size) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_exp_table controls = self->dsp;
    double sampling_rate = asig_server_get_sample_rate(&((Server *)PyServer_get_server())->dsp);
    if (Table_nativeStatus(asig_exp_table_init(&self->dsp, (size_t)size, sampling_rate, NULL)) < 0 ||
        AsigTableOwner_bind(&self->owner, &self->dsp.storage) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->dsp.exp = controls.exp;
    self->dsp.inverse = controls.inverse;

    self->owner.minimum_size = 2;
    self->owner.maximum_size = INT_MAX / 2;

    ExpTable_generate(self);
    if (PyErr_Occurred())
    {
        Py_DECREF(self);
        return NULL;
    }

    return (PyObject *)self;
}

static PyObject *
ExpTable_setExp(ExpTable *self, PyObject *value)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete the exp attribute.");
        return PyLong_FromLong(-1);
    }

    if (! PyNumber_Check(value))
    {
        PyErr_SetString(PyExc_TypeError, "The exp attribute value must be a float.");
        return PyLong_FromLong(-1);
    }

    self->dsp.exp = PyFloat_AsDouble(value);

    ExpTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *
ExpTable_setInverse(ExpTable *self, PyObject *value)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete the inverse attribute.");
        return PyLong_FromLong(-1);
    }

    if (! PyLong_Check(value))
    {
        PyErr_SetString(PyExc_TypeError, "The inverse attribute value must be a boolean (True or False or 0 or 1).");
        return PyLong_FromLong(-1);
    }

    self->dsp.inverse = PyLong_AsLong(value);

    ExpTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *ExpTable_setSize(ExpTable *self, PyObject *value)
{
    Py_ssize_t size = PyLong_AsSsize_t(value);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (size < 2 || size > INT_MAX / 2)
    {
        PyErr_SetString(PyExc_ValueError, "Table size must be between 2 and INT_MAX / 2.");
        return NULL;
    }

    if (TableStream_checkResize(self->owner.tablestream) < 0)
    {
        return NULL;
    }

    size_t count = (size_t)PyList_GET_SIZE(self->pointslist);
    PyObject *points = PyList_New((Py_ssize_t)count);
    if (!points)
    {
        return NULL;
    }

    PyObject *source_points = PyList_GetSlice(self->pointslist, 0, (Py_ssize_t)count);
    if (!source_points || Table_validatePoints(source_points, self->dsp.storage.table.size) < 0)
    {
        Py_XDECREF(source_points);
        Py_DECREF(points);
        return NULL;
    }

    MYFLT factor = (MYFLT)size / self->dsp.storage.table.size;
    for (size_t i = 0; i < count; i++)
    {
        PyObject *point = PyList_GET_ITEM(source_points, (Py_ssize_t)i);
        PyObject *position = PyNumber_Long(PyTuple_GET_ITEM(point, 0));
        if (!position)
        {
            Py_DECREF(source_points);
            Py_DECREF(points);
            return NULL;
        }

        Py_ssize_t index = PyLong_AsSsize_t(position);
        Py_DECREF(position);
        PyObject *replacement = Py_BuildValue("(nO)", (Py_ssize_t)(index *factor), PyTuple_GET_ITEM(point, 1));
        if (!replacement)
        {
            Py_DECREF(source_points);
            Py_DECREF(points);
            return NULL;
        }

        PyList_SET_ITEM(points, (Py_ssize_t)i, replacement);
    }

    Py_DECREF(source_points);

    if (Table_validatePoints(points, (size_t)size) < 0)
    {
        Py_DECREF(points);
        return NULL;
    }

    asig_status status = asig_data_table_resize(&self->dsp.storage, (size_t)size);
    if (Table_nativeStatus(status) < 0)
    {
        Py_DECREF(points);
        return NULL;
    }

    Py_SETREF(self->pointslist, points);
    ExpTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *
ExpTable_getPoints(ExpTable *self)
{
    Py_INCREF(self->pointslist);

    return self->pointslist;
};

static PyObject *
ExpTable_replace(ExpTable *self, PyObject *value)
{
    if (value == NULL)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete the list attribute.");
        return PyLong_FromLong(-1);
    }

    if (! PyList_Check(value))
    {
        PyErr_SetString(PyExc_TypeError, "The amplitude list attribute value must be a list of tuples.");
        return PyLong_FromLong(-1);
    }

    if (Table_validatePoints(value, self->dsp.storage.table.size) < 0)
    {
        return NULL;
    }

    Py_INCREF(value);
    Py_DECREF(self->pointslist);
    self->pointslist = value;

    ExpTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Python type metadata for ExpTable_members. */
static PyMemberDef ExpTable_members[] =
{
    {"server", T_OBJECT_EX, offsetof(ExpTable, owner.server), READONLY, "Pyo server."},
    {"tablestream", T_OBJECT_EX, offsetof(ExpTable, owner.tablestream), READONLY, "Table stream object."},
    {"pointslist", T_OBJECT_EX, offsetof(ExpTable, pointslist), READONLY, "Harmonics amplitude values."},
    {NULL}  /*Sentinel */
};
/* Python type metadata for ExpTable_methods. */
static PyMethodDef ExpTable_methods[] =
{
    {"getServer", (PyCFunction)AsigTableOwner_getServer, METH_NOARGS, "Returns server object."},
    {"copy", (PyCFunction)AsigTableOwner_copy, METH_O, "Copy data from table given in argument."},
    {"copyData", (PyCFunction)AsigTableOwner_copyData, METH_VARARGS | METH_KEYWORDS, "Copy data from table given in argument."},
    {"rotate", (PyCFunction)AsigTableOwner_rotate, METH_VARARGS | METH_KEYWORDS, "Rotate table around position as argument."},
    {"setTable", (PyCFunction)AsigTableOwner_setTable, METH_O, "Sets the table content from a list of floats (must be the same size as the object size)."},
    {"getTable", (PyCFunction)AsigTableOwner_getTable, METH_NOARGS, "Returns a list of table samples."},
    {
        "getViewTable", (PyCFunction)AsigTableOwner_getViewTable, METH_VARARGS | METH_KEYWORDS, "Returns a list of pixel coordinates for drawing the table."
    }
    ,
    {"getTableStream", (PyCFunction)AsigTableOwner_getTableStream, METH_NOARGS, "Returns table stream object created by this table."},
    {"setData", (PyCFunction)AsigTableOwner_setData, METH_O, "Sets the table from samples in a text file."},
    {"setSize", (PyCFunction)ExpTable_setSize, METH_O, "Sets the size of the table in samples"},
    {"getSize", (PyCFunction)AsigTableOwner_getSize, METH_NOARGS, "Return the size of the table in samples"},
    {"getRate", (PyCFunction)AsigTableOwner_getRate, METH_NOARGS, "Return the frequency (in cps) that reads the table without pitch transposition."},
    {"put", (PyCFunction)AsigTableOwner_put, METH_VARARGS | METH_KEYWORDS, "Puts a value at specified position in the table."},
    {"get", (PyCFunction)AsigTableOwner_get, METH_VARARGS | METH_KEYWORDS, "Gets the value at specified position in the table."},
    {"getPoints", (PyCFunction)ExpTable_getPoints, METH_NOARGS, "Return the list of points."},
    {"setExp", (PyCFunction)ExpTable_setExp, METH_O, "Sets the exponent factor."},
    {"setInverse", (PyCFunction)ExpTable_setInverse, METH_O, "Sets the inverse factor."},
    {"replace", (PyCFunction)ExpTable_replace, METH_O, "Sets the harmonics amplitude list and generates a new waveform table."},
    {"normalize", (PyCFunction)AsigTableOwner_normalize, METH_VARARGS | METH_KEYWORDS, "Normalize table between -1 and 1."},
    {"reset", (PyCFunction)AsigTableOwner_reset, METH_NOARGS, "Resets table samples to 0.0"},
    {"removeDC", (PyCFunction)AsigTableOwner_removeDC, METH_NOARGS, "Filter out DC offset from the table's data."},
    {"reverse", (PyCFunction)AsigTableOwner_reverse, METH_NOARGS, "Reverse the table's data."},
    {"invert", (PyCFunction)AsigTableOwner_invert, METH_NOARGS, "Reverse the table's data in amplitude."},
    {"rectify", (PyCFunction)AsigTableOwner_rectify, METH_NOARGS, "Positive rectification of the table's data."},
    {"bipolarGain", (PyCFunction)AsigTableOwner_bipolarGain, METH_VARARGS | METH_KEYWORDS, "Apply different amp values to positive and negative samples."},
    {"lowpass", (PyCFunction)AsigTableOwner_lowpass, METH_VARARGS | METH_KEYWORDS, "Apply a one-pole lowpass filter on table's samples."},
    {"fadein", (PyCFunction)AsigTableOwner_fadein, METH_VARARGS | METH_KEYWORDS, "Apply a gradual increase in the level of the table's samples."},
    {"fadeout", (PyCFunction)AsigTableOwner_fadeout, METH_VARARGS | METH_KEYWORDS, "Apply a gradual decrease in the level of the table's samples."},
    {"pow", (PyCFunction)AsigTableOwner_pow, METH_VARARGS | METH_KEYWORDS, "Apply a power function on each sample in the table."},
    {"add", (PyCFunction)AsigTableOwner_add, METH_O, "Performs table addition."},
    {"sub", (PyCFunction)AsigTableOwner_sub, METH_O, "Performs table substraction."},
    {"mul", (PyCFunction)AsigTableOwner_mul, METH_O, "Performs table multiplication."},
    {"div", (PyCFunction)AsigTableOwner_div, METH_O, "Performs table division."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for ExpTableType_slots. */
static PyType_Slot ExpTableType_slots[] =
{
    {Py_tp_dealloc, ExpTable_dealloc},
    {Py_tp_doc, "ExpTable objects. Generates a table filled with one or more straight lines."},
    {Py_tp_traverse, ExpTable_traverse},
    {Py_tp_clear, ExpTable_clear},
    {Py_tp_methods, ExpTable_methods},
    {Py_tp_members, ExpTable_members},
    {Py_tp_new, ExpTable_new},
    {0, NULL}
};

/* Python type metadata for ExpTableType_spec. */
static PyType_Spec ExpTableType_spec =
{
    "_pyo.ExpTable_base",
    sizeof(ExpTable),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    ExpTableType_slots
};

PyTypeObject *
PyoCreateExpTableType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ExpTableType_spec, NULL);
}

/***********************/
/* SndTable structure */
/***********************/
/* Python ownership adapter for SndTable. */
typedef struct
{
    AsigTableOwner owner;
    asig_snd_table dsp;
} SndTable;

static int SndTable_traverse(SndTable *self, visitproc visit, void *arg)
{
    Py_VISIT(self->owner.server);
    Py_VISIT(self->owner.tablestream);

    return 0;
}

static int SndTable_clear(SndTable *self)
{
    AsigTableOwner_detach(&self->owner);
    asig_snd_table_destroy(&self->dsp);

    return 0;
}

static void SndTable_dealloc(SndTable *self)
{
    pyo_GC_UNTRACK(self);
    SndTable_clear(self);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *SndTable_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    const char *path;
    Py_ssize_t path_size;
    int channel = 0;
    MYFLT start = 0, stop = -1;
    static char *keywords[] = {"path", "chnl", "start", "stop", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_P_IFF, keywords, &path, &path_size, &channel, &start, &stop))
    {
        return NULL;
    }

    SndTable *self = (SndTable *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    double rate = asig_server_get_sample_rate(&((Server *)PyServer_get_server())->dsp);
    if (Table_nativeStatus(asig_snd_table_init(&self->dsp, rate, NULL)) < 0 ||
        AsigTableOwner_bind(&self->owner, &self->dsp.storage) < 0 ||
        (path[0] && Table_nativeStatus(asig_snd_table_load(&self->dsp, path, channel, start, stop)) < 0))
    {
        Py_DECREF(self);
        return NULL;
    }

    return (PyObject *)self;
}

static PyObject *
SndTable_getViewTable(SndTable *self, PyObject *args, PyObject *kwds)
{
    T_SIZE_T i, j, y, w, h, h2, step, size;
    T_SIZE_T count = 0;
    T_SIZE_T yOffset = 0;
    MYFLT absin, fstep;
    MYFLT begin = 0.0;
    MYFLT end = -1.0;
    PyObject *samples, *tuple;
    PyObject *sizetmp = NULL;

    static char *kwlist[] = {"size", "begin", "end", "yOffset", NULL};

    if (! PyArg_ParseTupleAndKeywords(args, kwds, TYPE__OFFI, kwlist, &sizetmp, &begin, &end, &yOffset))
    {
        Py_RETURN_NONE;
    }

    if (end <= 0.0)
    {
        end = self->dsp.storage.table.size;
    }
    else
    {
        end = end *self->dsp.host_rate;

        if (end > self->dsp.storage.table.size)
        {
            end = self->dsp.storage.table.size;
        }
    }

    if (begin < 0.0)
    {
        begin = 0;
    }
    else
    {
        begin = begin *self->dsp.host_rate;

        if (begin >= end)
        {
            begin = 0;
        }
    }

    size = (T_SIZE_T)(end - begin);

    if (sizetmp)
    {
        if (PyTuple_Check(sizetmp))
        {
            w = PyLong_AsLong(PyTuple_GET_ITEM(sizetmp, 0));
            h = PyLong_AsLong(PyTuple_GET_ITEM(sizetmp, 1));
        }
        else if (PyList_Check(sizetmp))
        {
            w = PyLong_AsLong(PyList_GET_ITEM(sizetmp, 0));
            h = PyLong_AsLong(PyList_GET_ITEM(sizetmp, 1));
        }
        else
        {
            w = 500;
            h = 200;
        }
    }
    else
    {
        w = 500;
        h = 200;
    }

    h2 = h / 2;
    step = (T_SIZE_T)(size / (MYFLT)(w));
    fstep = (MYFLT)(w) / (size - 1);

    if (step == 0)
    {
        samples = PyList_New(size);

        for (i = 0; i < size; i++)
        {
            tuple = PyTuple_New(2);
            PyTuple_SetItem(tuple, 0, PyLong_FromLong((int)(i *fstep)));
            PyTuple_SetItem(tuple, 1, PyLong_FromLong(-self->dsp.storage.table.data[i + (int)(begin)]*h2 + h2 + yOffset));
            PyList_SetItem(samples, i, tuple);
        }
    }
    else if (step < 32)
    {
        samples = PyList_New(w);

        for (i = 0; i < w; i++)
        {
            absin = 0.0;

            for (j = 0; j < step; j++)
            {
                absin += -self->dsp.storage.table.data[(T_SIZE_T)(begin) + count];
                count++;
            }

            y = (T_SIZE_T)(absin / step *h2);
            tuple = PyTuple_New(2);
            PyTuple_SetItem(tuple, 0, PyLong_FromLong(i));
            PyTuple_SetItem(tuple, 1, PyLong_FromLong(h2 + y + yOffset));
            PyList_SetItem(samples, i, tuple);
        }
    }
    else
    {
        samples = PyList_New(w *2);

        for (i = 0; i < w; i++)
        {
            absin = 0.0;

            for (j = 0; j < step; j++)
            {
                if (MYFABS(self->dsp.storage.table.data[(T_SIZE_T)(begin) + count]) > absin)
                {
                    absin = -self->dsp.storage.table.data[(T_SIZE_T)(begin) + count];
                }

                count++;
            }

            y = (T_SIZE_T)(absin *h2);
            tuple = PyTuple_New(2);
            PyTuple_SetItem(tuple, 0, PyLong_FromLong(i));
            PyTuple_SetItem(tuple, 1, PyLong_FromLong(h2 - y + yOffset));
            PyList_SetItem(samples, i *2, tuple);
            tuple = PyTuple_New(2);
            PyTuple_SetItem(tuple, 0, PyLong_FromLong(i));
            PyTuple_SetItem(tuple, 1, PyLong_FromLong(h2 + y + yOffset));
            PyList_SetItem(samples, i *2 + 1, tuple);
        }
    }

    return samples;
};

static PyObject *SndTable_getEnvelope(SndTable *self, PyObject *arg)
{
    Py_ssize_t count = PyLong_AsSsize_t(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (count < 1 || (size_t)count > self->dsp.storage.table.size)
    {
        PyErr_SetString(PyExc_ValueError, "Envelope count must lie within the logical table size.");
        return NULL;
    }

    MYFLT *values = PyMem_Malloc((size_t)count *sizeof(*values));
    if (!values)
    {
        return PyErr_NoMemory();
    }

    asig_snd_table_envelope(&self->dsp, values, (size_t)count);
    PyObject *result = PyList_New(count);
    if (result)
    {
        for (Py_ssize_t i = 0; i < count; i++)
        {
            PyObject *value = PyFloat_FromDouble(values[i]);
            if (!value)
            {
                Py_CLEAR(result);
                break;
            }

            PyList_SET_ITEM(result, i, value);
        }
    }

    PyMem_Free(values);

    return result;
};

static PyObject *SndTable_setSound(SndTable *self, PyObject *args, PyObject *kwds)
{
    const char *path;
    Py_ssize_t path_size;
    int channel = 0;
    MYFLT start = 0, stop = -1;
    static char *keywords[] = {"path", "chnl", "start", "stop", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_P_IFF, keywords, &path, &path_size, &channel, &start, &stop) ||
        TableStream_checkResize(self->owner.tablestream) < 0)
    {
        return NULL;
    }

    if (Table_nativeStatus(asig_snd_table_load(&self->dsp, path, channel, start, stop)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *SndTable_append(SndTable *self, PyObject *args, PyObject *kwds)
{
    const char *path;
    Py_ssize_t path_size;
    int channel = 0;
    MYFLT start = 0, stop = -1, crossfade = 0;
    static char *keywords[] = {"path", "crossfade", "chnl", "start", "stop", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        TYPE_P_FIFF,
        keywords,
        &path,
        &path_size,
        &crossfade,
        &channel,
        &start,
        &stop
    ) ||
        TableStream_checkResize(self->owner.tablestream) < 0)
    {
        return NULL;
    }

    if (Table_nativeStatus(
        asig_snd_table_insert(
            &self->dsp,
            path,
            channel,
            start,
            stop,
            crossfade < 0 ? 0 : crossfade,
            (MYFLT)(self->dsp.storage.table.size / self->dsp.storage.table.sampling_rate + 1)
        )
    ) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *SndTable_insert(SndTable *self, PyObject *args, PyObject *kwds)
{
    const char *path;
    Py_ssize_t path_size;
    int channel = 0;
    MYFLT start = 0, stop = -1, crossfade = 0, position = 0;
    static char *keywords[] = {"path", "pos", "crossfade", "chnl", "start", "stop", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        TYPE_P_FFIFF,
        keywords,
        &path,
        &path_size,
        &position,
        &crossfade,
        &channel,
        &start,
        &stop
    ) ||
        TableStream_checkResize(self->owner.tablestream) < 0)
    {
        return NULL;
    }

    if (Table_nativeStatus(
        asig_snd_table_insert( &self->dsp, path, channel, start, stop, crossfade < 0 ? 0 : crossfade, position )
    ) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *SndTable_setSize(SndTable *self, PyObject *value)
{
    Py_ssize_t size = PyLong_AsSsize_t(value);
    if (PyErr_Occurred() || TableStream_checkResize(self->owner.tablestream) < 0 ||
        Table_nativeStatus(asig_data_table_resize(&self->dsp.storage, (size_t)size)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *SndTable_getRate(SndTable *self)
{
    MYFLT rate = asig_server_get_sample_rate(&((Server *)self->owner.server)->dsp);
    MYFLT file_rate = self->dsp.storage.table.sampling_rate;

    return PyFloat_FromDouble(rate * (file_rate / rate) / self->dsp.storage.table.size);
};

/* Python type metadata for SndTable_members. */
static PyMemberDef SndTable_members[] =
{
    {"server", T_OBJECT_EX, offsetof(SndTable, owner.server), READONLY, "Pyo server."},
    {"tablestream", T_OBJECT_EX, offsetof(SndTable, owner.tablestream), READONLY, "Table stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for SndTable_methods. */
static PyMethodDef SndTable_methods[] =
{
    {"getServer", (PyCFunction)AsigTableOwner_getServer, METH_NOARGS, "Returns server object."},
    {"copy", (PyCFunction)AsigTableOwner_copy, METH_O, "Copy data from table given in argument."},
    {"copyData", (PyCFunction)AsigTableOwner_copyData, METH_VARARGS | METH_KEYWORDS, "Copy data from table given in argument."},
    {"rotate", (PyCFunction)AsigTableOwner_rotate, METH_VARARGS | METH_KEYWORDS, "Rotate table around position as argument."},
    {"setTable", (PyCFunction)AsigTableOwner_setTable, METH_O, "Sets the table content from a list of floats (must be the same size as the object size)."},
    {"getTable", (PyCFunction)AsigTableOwner_getTable, METH_NOARGS, "Returns a list of table samples."},
    {
        "getViewTable", (PyCFunction)SndTable_getViewTable, METH_VARARGS | METH_KEYWORDS, "Returns a list of pixel coordinates for drawing the table."
    }
    ,
    {"getTableStream", (PyCFunction)AsigTableOwner_getTableStream, METH_NOARGS, "Returns table stream object created by this table."},
    {"getEnvelope", (PyCFunction)SndTable_getEnvelope, METH_O, "Returns X points envelope follower of the table."},
    {"setData", (PyCFunction)AsigTableOwner_setData, METH_O, "Sets the table from samples in a text file."},
    {"normalize", (PyCFunction)AsigTableOwner_normalize, METH_VARARGS | METH_KEYWORDS, "Normalize table samples"},
    {"reset", (PyCFunction)AsigTableOwner_reset, METH_NOARGS, "Resets table samples to 0.0"},
    {"removeDC", (PyCFunction)AsigTableOwner_removeDC, METH_NOARGS, "Filter out DC offset from the table's data."},
    {"reverse", (PyCFunction)AsigTableOwner_reverse, METH_NOARGS, "Reverse the table's data."},
    {"invert", (PyCFunction)AsigTableOwner_invert, METH_NOARGS, "Reverse the table's data in amplitude."},
    {"rectify", (PyCFunction)AsigTableOwner_rectify, METH_NOARGS, "Positive rectification of the table's data."},
    {"bipolarGain", (PyCFunction)AsigTableOwner_bipolarGain, METH_VARARGS | METH_KEYWORDS, "Apply different amp values to positive and negative samples."},
    {"lowpass", (PyCFunction)AsigTableOwner_lowpass, METH_VARARGS | METH_KEYWORDS, "Apply a one-pole lowpass filter on table's samples."},
    {"fadein", (PyCFunction)AsigTableOwner_fadein, METH_VARARGS | METH_KEYWORDS, "Apply a gradual increase in the level of the table's samples."},
    {"fadeout", (PyCFunction)AsigTableOwner_fadeout, METH_VARARGS | METH_KEYWORDS, "Apply a gradual decrease in the level of the table's samples."},
    {"pow", (PyCFunction)AsigTableOwner_pow, METH_VARARGS | METH_KEYWORDS, "Apply a power function on each sample in the table."},
    {"put", (PyCFunction)AsigTableOwner_put, METH_VARARGS | METH_KEYWORDS, "Puts a value at specified position in the table."},
    {"get", (PyCFunction)AsigTableOwner_get, METH_VARARGS | METH_KEYWORDS, "Gets the value at specified position in the table."},
    {"setSound", (PyCFunction)SndTable_setSound, METH_VARARGS | METH_KEYWORDS, "Load a new sound in the table."},
    {"append", (PyCFunction)SndTable_append, METH_VARARGS | METH_KEYWORDS, "Append a sound in the table."},
    {"insert", (PyCFunction)SndTable_insert, METH_VARARGS | METH_KEYWORDS, "Insert a sound in the table."},
    {"setSize", (PyCFunction)SndTable_setSize, METH_O, "Sets the size of the table in samples"},
    {"getSize", (PyCFunction)AsigTableOwner_getSize, METH_NOARGS, "Return the size of the table in samples."},
    {"getRate", (PyCFunction)SndTable_getRate, METH_NOARGS, "Return the frequency (in cps) that reads the sound without pitch transposition."},
    {"add", (PyCFunction)AsigTableOwner_add, METH_O, "Performs table addition."},
    {"sub", (PyCFunction)AsigTableOwner_sub, METH_O, "Performs table substraction."},
    {"mul", (PyCFunction)AsigTableOwner_mul, METH_O, "Performs table multiplication."},
    {"div", (PyCFunction)AsigTableOwner_div, METH_O, "Performs table division."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for SndTableType_slots. */
static PyType_Slot SndTableType_slots[] =
{
    {Py_tp_dealloc, SndTable_dealloc},
    {Py_tp_doc, "SndTable objects. Generates a table filled with a soundfile."},
    {Py_tp_traverse, SndTable_traverse},
    {Py_tp_clear, SndTable_clear},
    {Py_tp_methods, SndTable_methods},
    {Py_tp_members, SndTable_members},
    {Py_tp_new, SndTable_new},
    {0, NULL}
};

/* Python type metadata for SndTableType_spec. */
static PyType_Spec SndTableType_spec =
{
    "_pyo.SndTable_base",
    sizeof(SndTable),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    SndTableType_slots
};

PyTypeObject *
PyoCreateSndTableType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SndTableType_spec, NULL);
}

/***********************/
/* NewTable structure */
/***********************/
/* Python ownership adapter for NewTable. */
typedef struct
{
    AsigTableOwner owner;
    asig_new_table dsp;
} NewTable;

static int NewTable_traverse(NewTable *self, visitproc visit, void *arg)
{
    Py_VISIT(self->owner.server);
    Py_VISIT(self->owner.tablestream);

    return 0;
}

static int NewTable_clear(NewTable *self)
{
    AsigTableOwner_detach(&self->owner);
    asig_new_table_destroy(&self->dsp);

    return 0;
}

static void NewTable_dealloc(NewTable *self)
{
    pyo_GC_UNTRACK(self);
    NewTable_clear(self);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

/* Resize concrete storage without bypassing native owner metadata. */
static asig_status NewTable_resize(void *object, size_t size)
{

    return asig_new_table_set_size(object, size);
}

static PyObject *NewTable_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    MYFLT length, feedback = 0;
    PyObject *init = NULL;
    static char *keywords[] = {"length", "init", "feedback", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_F_OF, keywords, &length, &init, &feedback))
    {
        return NULL;
    }

    NewTable *self = (NewTable *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    double rate = asig_server_get_sample_rate(&((Server *)PyServer_get_server())->dsp);
    if (Table_nativeStatus(asig_new_table_init(&self->dsp, length, rate, feedback, NULL)) < 0 ||
        AsigTableOwner_bind(&self->owner, &self->dsp.storage) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (init && init != Py_None && !(PyList_Check(init) && PyList_GET_SIZE(init) == 0))
    {
        Py_ssize_t count;
        MYFLT *samples = AsigTableOwner_parseList(init, &count);
        if (!samples)
        {
            Py_DECREF(self);
            return NULL;
        }

        size_t size = self->dsp.storage.table.size;
        size_t copied = (size_t)count < size ? (size_t)count : size;
        memcpy(self->dsp.storage.table.data, samples, copied *sizeof(*samples));
        self->dsp.storage.table.data[size] = self->dsp.storage.table.data[0];
        PyMem_Free(samples);
    }

    self->owner.resize = NewTable_resize;
    self->owner.object = &self->dsp;

    return (PyObject *)self;
}

static PyObject *
NewTable_getViewTable(NewTable *self, PyObject *args, PyObject *kwds)
{
    T_SIZE_T i, j, y, w, h, h2, step, size;
    T_SIZE_T count = 0;
    T_SIZE_T yOffset = 0;
    MYFLT absin, fstep;
    MYFLT begin = 0.0;
    MYFLT end = -1.0;
    PyObject *samples, *tuple;
    PyObject *sizetmp = NULL;

    static char *kwlist[] = {"size", "begin", "end", "yOffset", NULL};

    if (! PyArg_ParseTupleAndKeywords(args, kwds, TYPE__OFFI, kwlist, &sizetmp, &begin, &end, &yOffset))
    {
        return PyLong_FromLong(-1);
    }

    if (end <= 0.0)
    {
        end = self->dsp.storage.table.size;
    }
    else
    {
        end = end *self->dsp.storage.table.sampling_rate;

        if (end > self->dsp.storage.table.size)
        {
            end = self->dsp.storage.table.size;
        }
    }

    if (begin < 0.0)
    {
        begin = 0;
    }
    else
    {
        begin = begin *self->dsp.storage.table.sampling_rate;

        if (begin >= end)
        {
            begin = 0;
        }
    }

    size = (T_SIZE_T)(end - begin);

    if (sizetmp)
    {
        if (PyTuple_Check(sizetmp))
        {
            w = PyLong_AsLong(PyTuple_GET_ITEM(sizetmp, 0));
            h = PyLong_AsLong(PyTuple_GET_ITEM(sizetmp, 1));
        }
        else if (PyList_Check(sizetmp))
        {
            w = PyLong_AsLong(PyList_GET_ITEM(sizetmp, 0));
            h = PyLong_AsLong(PyList_GET_ITEM(sizetmp, 1));
        }
        else
        {
            w = 500;
            h = 200;
        }
    }
    else
    {
        w = 500;
        h = 200;
    }

    h2 = h / 2;
    step = (T_SIZE_T)(size / (MYFLT)(w));
    fstep = (MYFLT)(w) / (size - 1);

    if (step == 0)
    {
        samples = PyList_New(size);

        for (i = 0; i < size; i++)
        {
            tuple = PyTuple_New(2);
            PyTuple_SetItem(tuple, 0, PyLong_FromLong((T_SIZE_T)(i *fstep)));
            PyTuple_SetItem(tuple, 1, PyLong_FromLong(-self->dsp.storage.table.data[i + (T_SIZE_T)(begin)]*h2 + h2 + yOffset));
            PyList_SetItem(samples, i, tuple);
        }
    }
    else if (step < 32)
    {
        samples = PyList_New(w);

        for (i = 0; i < w; i++)
        {
            absin = 0.0;

            for (j = 0; j < step; j++)
            {
                absin += -self->dsp.storage.table.data[(T_SIZE_T)(begin) + count];
                count++;
            }

            y = (int)(absin / step *h2);
            tuple = PyTuple_New(2);
            PyTuple_SetItem(tuple, 0, PyLong_FromLong(i));
            PyTuple_SetItem(tuple, 1, PyLong_FromLong(h2 + y + yOffset));
            PyList_SetItem(samples, i, tuple);
        }
    }
    else
    {
        samples = PyList_New(w *2);

        for (i = 0; i < w; i++)
        {
            absin = 0.0;

            for (j = 0; j < step; j++)
            {
                if (MYFABS(self->dsp.storage.table.data[(T_SIZE_T)(begin) + count]) > absin)
                {
                    absin = -self->dsp.storage.table.data[(T_SIZE_T)(begin) + count];
                }

                count++;
            }

            y = (T_SIZE_T)(absin *h2);
            tuple = PyTuple_New(2);
            PyTuple_SetItem(tuple, 0, PyLong_FromLong(i));
            PyTuple_SetItem(tuple, 1, PyLong_FromLong(h2 - y + yOffset));
            PyList_SetItem(samples, i *2, tuple);
            tuple = PyTuple_New(2);
            PyTuple_SetItem(tuple, 0, PyLong_FromLong(i));
            PyTuple_SetItem(tuple, 1, PyLong_FromLong(h2 + y + yOffset));
            PyList_SetItem(samples, i *2 + 1, tuple);
        }
    }

    return samples;
};

static PyObject *NewTable_setLength(NewTable *self, PyObject *value)
{
    MYFLT length = PyFloat_AsDouble(value);
    if (PyErr_Occurred() || TableStream_checkResize(self->owner.tablestream) < 0 ||
        Table_nativeStatus(asig_new_table_set_length(&self->dsp, length)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *NewTable_setSize(NewTable *self, PyObject *value)
{
    Py_ssize_t size = PyLong_AsSsize_t(value);
    if (PyErr_Occurred() || TableStream_checkResize(self->owner.tablestream) < 0 ||
        Table_nativeStatus(asig_new_table_set_size(&self->dsp, (size_t)size)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *
NewTable_getLength(NewTable *self)
{
    return PyFloat_FromDouble(self->dsp.length);
};

static PyObject *NewTable_setFeedback(NewTable *self, PyObject *value)
{
    MYFLT feedback = PyFloat_AsDouble(value);
    if (PyErr_Occurred() || !isfinite(feedback))
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_ValueError, "Feedback must be finite.");
        }

        return NULL;
    }

    self->dsp.storage.table.feedback = feedback < -1 ? -1 : feedback > 1 ? 1 : feedback;
    Py_RETURN_NONE;
}

/* Python type metadata for NewTable_members. */
static PyMemberDef NewTable_members[] =
{
    {"server", T_OBJECT_EX, offsetof(NewTable, owner.server), READONLY, "Pyo server."},
    {"tablestream", T_OBJECT_EX, offsetof(NewTable, owner.tablestream), READONLY, "Table stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for NewTable_methods. */
static PyMethodDef NewTable_methods[] =
{
    {"getServer", (PyCFunction)AsigTableOwner_getServer, METH_NOARGS, "Returns server object."},
    {"setTable", (PyCFunction)AsigTableOwner_setTable, METH_O, "Sets the table content from a list of floats (must be the same size as the object size)."},
    {"getTable", (PyCFunction)AsigTableOwner_getTable, METH_NOARGS, "Returns a list of table samples."},
    {
        "getViewTable", (PyCFunction)NewTable_getViewTable, METH_VARARGS | METH_KEYWORDS, "Returns a list of pixel coordinates for drawing the table."
    }
    ,
    {"getTableStream", (PyCFunction)AsigTableOwner_getTableStream, METH_NOARGS, "Returns table stream object created by this table."},
    {"setFeedback", (PyCFunction)NewTable_setFeedback, METH_O, "Feedback sets the amount of old data to mix with a new recording."},
    {"setData", (PyCFunction)AsigTableOwner_setData, METH_O, "Sets the table from samples in a text file."},
    {"setLength", (PyCFunction)NewTable_setLength, METH_O, "Change the size, given in seconds, of the table."},
    {"setSize", (PyCFunction)NewTable_setSize, METH_O, "Change the size, given in samples, of the table."},
    {"copy", (PyCFunction)AsigTableOwner_copy, METH_O, "Copy data from table given in argument."},
    {"copyData", (PyCFunction)AsigTableOwner_copyData, METH_VARARGS | METH_KEYWORDS, "Copy data from table given in argument."},
    {"rotate", (PyCFunction)AsigTableOwner_rotate, METH_VARARGS | METH_KEYWORDS, "Rotate table around position as argument."},
    {"normalize", (PyCFunction)AsigTableOwner_normalize, METH_VARARGS | METH_KEYWORDS, "Normalize table samples"},
    {"reset", (PyCFunction)AsigTableOwner_reset, METH_NOARGS, "Resets table samples to 0.0"},
    {"removeDC", (PyCFunction)AsigTableOwner_removeDC, METH_NOARGS, "Filter out DC offset from the table's data."},
    {"reverse", (PyCFunction)AsigTableOwner_reverse, METH_NOARGS, "Reverse the table's data."},
    {"invert", (PyCFunction)AsigTableOwner_invert, METH_NOARGS, "Reverse the table's data in amplitude."},
    {"rectify", (PyCFunction)AsigTableOwner_rectify, METH_NOARGS, "Positive rectification of the table's data."},
    {"bipolarGain", (PyCFunction)AsigTableOwner_bipolarGain, METH_VARARGS | METH_KEYWORDS, "Apply different amp values to positive and negative samples."},
    {"lowpass", (PyCFunction)AsigTableOwner_lowpass, METH_VARARGS | METH_KEYWORDS, "Apply a one-pole lowpass filter on table's samples."},
    {"fadein", (PyCFunction)AsigTableOwner_fadein, METH_VARARGS | METH_KEYWORDS, "Apply a gradual increase in the level of the table's samples."},
    {"fadeout", (PyCFunction)AsigTableOwner_fadeout, METH_VARARGS | METH_KEYWORDS, "Apply a gradual decrease in the level of the table's samples."},
    {"pow", (PyCFunction)AsigTableOwner_pow, METH_VARARGS | METH_KEYWORDS, "Apply a power function on each sample in the table."},
    {"put", (PyCFunction)AsigTableOwner_put, METH_VARARGS | METH_KEYWORDS, "Puts a value at specified position in the table."},
    {"get", (PyCFunction)AsigTableOwner_get, METH_VARARGS | METH_KEYWORDS, "Gets the value at specified position in the table."},
    {"getSize", (PyCFunction)AsigTableOwner_getSize, METH_NOARGS, "Return the size of the table in samples."},
    {"getLength", (PyCFunction)NewTable_getLength, METH_NOARGS, "Return the length of the table in seconds."},
    {"getRate", (PyCFunction)AsigTableOwner_getRate, METH_NOARGS, "Return the frequency (in cps) that reads the sound without pitch transposition."},
    {"add", (PyCFunction)AsigTableOwner_add, METH_O, "Performs table addition."},
    {"sub", (PyCFunction)AsigTableOwner_sub, METH_O, "Performs table substraction."},
    {"mul", (PyCFunction)AsigTableOwner_mul, METH_O, "Performs table multiplication."},
    {"div", (PyCFunction)AsigTableOwner_div, METH_O, "Performs table division."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for NewTableType_slots. */
static PyType_Slot NewTableType_slots[] =
{
    {Py_tp_dealloc, NewTable_dealloc},
    {Py_tp_doc, "NewTable objects. Generates an empty table."},
    {Py_tp_traverse, NewTable_traverse},
    {Py_tp_clear, NewTable_clear},
    {Py_tp_methods, NewTable_methods},
    {Py_tp_members, NewTable_members},
    {Py_tp_new, NewTable_new},
    {0, NULL}
};

/* Python type metadata for NewTableType_spec. */
static PyType_Spec NewTableType_spec =
{
    "_pyo.NewTable_base",
    sizeof(NewTable),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    NewTableType_slots
};

PyTypeObject *
PyoCreateNewTableType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &NewTableType_spec, NULL);
}
/***********************/
/* DataTable structure */
/***********************/
/* Python table references and native allocation owner. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    TableStream *tablestream;
    asig_data_table dsp;
} DataTable;

static int DataTable_traverse(DataTable *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->tablestream);
    return 0;
}

static int DataTable_clear(DataTable *self)
{
    if (self->tablestream)
    {
        self->tablestream->core = NULL;
        Py_CLEAR(self->tablestream->owner);
    }

    asig_data_table_destroy(&self->dsp);

    Py_CLEAR(self->tablestream);
    Py_CLEAR(self->server);

    return 0;
}

static void DataTable_dealloc(DataTable *self)
{
    pyo_GC_UNTRACK(self);
    DataTable_clear(self);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

/* Convert before mutation so Python conversion errors leave native samples intact. */
static MYFLT *DataTable_parseList(PyObject *arg, Py_ssize_t *size)
{
    if (!PyList_Check(arg))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a list of samples.");
        return NULL;
    }

    *size = PyList_GET_SIZE(arg);
    if (*size <= 0 || (size_t)*size > SIZE_MAX / sizeof(MYFLT))
    {
        PyErr_SetString(PyExc_ValueError, "A table must contain at least one sample.");
        return NULL;
    }

    MYFLT *samples = PyMem_Malloc((size_t)*size * sizeof(*samples));
    if (!samples)
    {
        PyErr_NoMemory();
        return NULL;
    }

    for (Py_ssize_t i = 0; i < *size; i++)
    {
        samples[i] = PyFloat_AsDouble(PyList_GET_ITEM(arg, i));
        if (PyErr_Occurred())
        {
            PyMem_Free(samples);
            return NULL;
        }
    }

    return samples;
}

static PyObject *DataTable_setTable(DataTable *self, PyObject *arg)
{
    Py_ssize_t size;
    MYFLT *samples = DataTable_parseList(arg, &size);
    if (!samples)
    {
        return NULL;
    }

    if ((size_t)size != self->dsp.table.size)
    {
        PyMem_Free(samples);
        PyErr_SetString(PyExc_TypeError, "New table must have the same size.");
        return NULL;
    }

    asig_table_set(&self->dsp.table, samples);

    PyMem_Free(samples);

    Py_RETURN_NONE;
}

static PyObject *DataTable_setData(DataTable *self, PyObject *arg)
{
    Py_ssize_t size;
    MYFLT *samples = DataTable_parseList(arg, &size);
    if (!samples)
    {
        return NULL;
    }

    if ((size_t)size != self->dsp.table.size)
    {
        if (TableStream_checkResize(self->tablestream) < 0)
        {
            PyMem_Free(samples);
            return NULL;
        }

        asig_status status = asig_data_table_resize(&self->dsp, (size_t)size);
        if (status != ASIG_OK)
        {
            PyMem_Free(samples);
            return PyErr_NoMemory();
        }
    }

    asig_table_set(&self->dsp.table, samples);

    PyMem_Free(samples);

    Py_RETURN_NONE;
}

static PyObject *DataTable_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    Py_ssize_t size;
    PyObject *init = NULL;

    static char *keywords[] = {"size", "init", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "n|O", keywords, &size, &init))
    {
        return NULL;
    }

    if (size <= 0)
    {
        PyErr_SetString(PyExc_ValueError, "Table size must be positive.");
        return NULL;
    }

    DataTable *self = (DataTable *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    self->server = PyServer_get_server();
    Py_XINCREF(self->server);
    if (!self->server)
    {
        PyErr_SetString(PyExc_RuntimeError, "A server is required.");
        Py_DECREF(self);
        return NULL;
    }

    asig_status status = asig_data_table_init_from_server(&self->dsp, (size_t)size, &((Server *)self->server)->dsp, NULL);
    if (status != ASIG_OK)
    {
        if (status == ASIG_OUT_OF_MEMORY)
        {
            PyErr_NoMemory();
        }
        else
        {
            PyErr_SetString(PyExc_ValueError, "Invalid table size or sampling rate.");
        }

        Py_DECREF(self);
        return NULL;
    }

    self->tablestream = (TableStream *)PyoType_GetCurrent(PYO_RUNTIME_TYPE_TABLE_STREAM)->tp_alloc(
        PyoType_GetCurrent(PYO_RUNTIME_TYPE_TABLE_STREAM), 0
    );

    if (!self->tablestream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->tablestream->core = &self->dsp.table;
    if (init && init != Py_None)
    {
        PyObject *result = DataTable_setTable(self, init);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    return (PyObject *)self;
}

static PyObject *DataTable_getServer(DataTable *self)
{
    GET_SERVER
}

static PyObject *DataTable_getTableStream(DataTable *self)
{
    GET_TABLE_STREAM
}

static PyObject *DataTable_getSize(DataTable *self)
{
    return PyLong_FromSize_t(self->dsp.table.size);
}

static PyObject *DataTable_getRate(DataTable *self)
{
    double rate = asig_server_get_sample_rate(&((Server *)self->server)->dsp);
    return PyFloat_FromDouble((MYFLT)rate / self->dsp.table.size);
}

static PyObject *DataTable_getTable(DataTable *self)
{
    PyObject *samples = PyList_New((Py_ssize_t)self->dsp.table.size);
    if (!samples)
    {
        return NULL;
    }

    for (Py_ssize_t i = 0; i < (Py_ssize_t)self->dsp.table.size; i++)
    {
        PyObject *value = PyFloat_FromDouble(self->dsp.table.data[i]);
        if (!value)
        {
            Py_DECREF(samples);
            return NULL;
        }

        PyList_SET_ITEM(samples, i, value);
    }

    return samples;
}

static PyObject *DataTable_getViewTable(DataTable *self, PyObject *args, PyObject *kwds)
{
    PyObject *size;
    int width = 500, height = 200;

    static char *keywords[] = {"size", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O", keywords, &size))
    {
        return NULL;
    }

    if (PyTuple_Check(size) || PyList_Check(size))
    {
        PyObject *sequence = PySequence_Fast(size, "Expected drawing dimensions.");
        if (!sequence)
        {
            return NULL;
        }

        if (PySequence_Fast_GET_SIZE(sequence) != 2)
        {
            Py_DECREF(sequence);
            PyErr_SetString(PyExc_ValueError, "Expected width and height.");
            return NULL;
        }

        width = PyLong_AsLong(PySequence_Fast_GET_ITEM(sequence, 0));
        height = PyLong_AsLong(PySequence_Fast_GET_ITEM(sequence, 1));

        Py_DECREF(sequence);
        if (PyErr_Occurred())
        {
            return NULL;
        }
    }

    if (width <= 0 || height <= 0)
    {
        PyErr_SetString(PyExc_ValueError, "Drawing dimensions must be positive.");
        return NULL;
    }

    int amplitude = height / 2 - 2;
    float step = (float)self->dsp.table.size / (float)width;

    PyObject *samples = PyList_New(width);
    if (!samples)
    {
        return NULL;
    }

    for (int i = 0; i < width; i++)
    {
        int y = self->dsp.table.data[(ptrdiff_t)(i * step)] * amplitude + amplitude + 2;
        PyObject *point = Py_BuildValue("(ii)", i, height - y);
        if (!point)
        {
            Py_DECREF(samples);
            return NULL;
        }

        PyList_SET_ITEM(samples, i, point);
    }

    return samples;
}

static PyObject *DataTable_reset(DataTable *self)
{
    asig_table_reset(&self->dsp.table);
    Py_RETURN_NONE;
}

static PyObject *DataTable_removeDC(DataTable *self)
{
    asig_table_remove_dc(&self->dsp.table);
    Py_RETURN_NONE;
}

static PyObject *DataTable_reverse(DataTable *self)
{
    asig_table_reverse(&self->dsp.table);
    Py_RETURN_NONE;
}

static PyObject *DataTable_invert(DataTable *self)
{
    asig_table_invert(&self->dsp.table);
    Py_RETURN_NONE;
}

static PyObject *DataTable_rectify(DataTable *self)
{
    asig_table_rectify(&self->dsp.table);
    Py_RETURN_NONE;
}

static PyObject *DataTable_normalize(DataTable *self, PyObject *args, PyObject *kwds)
{
    MYFLT level = .99;

    static char *keywords[] = {"level", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_F, keywords, &level))
    {
        return NULL;
    }

    asig_table_normalize(&self->dsp.table, level);
    Py_RETURN_NONE;
}

static PyObject *DataTable_bipolarGain(DataTable *self, PyObject *args, PyObject *kwds)
{
    MYFLT positive = 1, negative = 1;

    static char *keywords[] = {"gpos", "gneg", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE__FF, keywords, &positive, &negative))
    {
        return NULL;
    }

    asig_table_bipolar_gain(&self->dsp.table, positive, negative);
    Py_RETURN_NONE;
}

static PyObject *DataTable_pow(DataTable *self, PyObject *args, PyObject *kwds)
{
    MYFLT exponent;

    static char *keywords[] = {"exp", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_F, keywords, &exponent))
    {
        return NULL;
    }

    asig_table_power(&self->dsp.table, exponent);
    Py_RETURN_NONE;
}

static PyObject *DataTable_lowpass(DataTable *self, PyObject *args, PyObject *kwds)
{
    MYFLT frequency;

    static char *keywords[] = {"freq", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_F, keywords, &frequency))
    {
        return NULL;
    }

    asig_table_lowpass(&self->dsp.table, frequency, asig_server_get_sample_rate(&((Server *)self->server)->dsp));
    Py_RETURN_NONE;
}

static PyObject *DataTable_fadein(DataTable *self, PyObject *args, PyObject *kwds)
{
    MYFLT duration;
    int shape = ASIG_TABLE_FADE_LINEAR;

    static char *keywords[] = {"dur", "shape", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_F_I, keywords, &duration, &shape))
    {
        return NULL;
    }

    asig_table_fade(
        &self->dsp.table,
        duration,
        (asig_table_fade_shape)shape,
        0,
        asig_server_get_sample_rate(&((Server *)self->server)->dsp)
    );
    Py_RETURN_NONE;
}

static PyObject *DataTable_fadeout(DataTable *self, PyObject *args, PyObject *kwds)
{
    MYFLT duration;
    int shape = ASIG_TABLE_FADE_LINEAR;

    static char *keywords[] = {"dur", "shape", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_F_I, keywords, &duration, &shape))
    {
        return NULL;
    }

    asig_table_fade(
        &self->dsp.table,
        duration,
        (asig_table_fade_shape)shape,
        1,
        asig_server_get_sample_rate(&((Server *)self->server)->dsp)
    );
    Py_RETURN_NONE;
}

static PyObject *DataTable_rotate(DataTable *self, PyObject *args, PyObject *kwds)
{
    Py_ssize_t position;

    static char *keywords[] = {"pos", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "n", keywords, &position))
    {
        return NULL;
    }

    asig_table_rotate(&self->dsp.table, position);
    Py_RETURN_NONE;
}

/* Parse Python indices while numerical mutation remains native. */
static int DataTable_index(DataTable *self, Py_ssize_t *position)
{
    Py_ssize_t size = (Py_ssize_t)self->dsp.table.size;
    if (*position < -size || *position >= size)
    {
        PyErr_SetString(PyExc_IndexError, "Position outside table boundaries.");
        return -1;
    }

    if (*position < 0)
    {
        *position += size;
    }

    return 0;
}

static PyObject *DataTable_put(DataTable *self, PyObject *args, PyObject *kwds)
{
    MYFLT value;
    Py_ssize_t position = 0;

    static char *keywords[] = {"value", "pos", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_F_N, keywords, &value, &position) ||
        DataTable_index(self, &position) < 0)
    {
        return NULL;
    }

    self->dsp.table.data[position] = value;
    Py_RETURN_NONE;
}

static PyObject *DataTable_get(DataTable *self, PyObject *args, PyObject *kwds)
{
    Py_ssize_t position;

    static char *keywords[] = {"pos", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "n", keywords, &position) || DataTable_index(self, &position) < 0)
    {
        return NULL;
    }

    return PyFloat_FromDouble(self->dsp.table.data[position]);
}

static PyObject *DataTable_copy(DataTable *self, PyObject *arg)
{
    TableStream *source = Asig_GetTable(arg);
    if (!source)
    {
        return NULL;
    }

    if (source->core->size < self->dsp.table.size)
    {
        Py_DECREF(source);
        PyErr_SetString(PyExc_ValueError, "Source table is too short.");
        return NULL;
    }

    asig_table_set(&self->dsp.table, source->core->data);
    Py_DECREF(source);
    Py_RETURN_NONE;
}

static PyObject *DataTable_copyData(DataTable *self, PyObject *args, PyObject *kwds)
{
    PyObject *object;
    Py_ssize_t source_pos = 0, destination_pos = 0, length = -1;

    static char *keywords[] = {"table", "srcpos", "destpos", "length", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|nnn", keywords,
            &object, &source_pos, &destination_pos, &length))
    {
        return NULL;
    }

    TableStream *source = Asig_GetTable(object);
    if (!source)
    {
        return NULL;
    }

    Py_ssize_t size = (Py_ssize_t)source->core->size;
    Py_ssize_t destination_size = (Py_ssize_t)self->dsp.table.size;
    if (source_pos < -size || source_pos >= size || DataTable_index(self, &destination_pos) < 0)
    {
        Py_DECREF(source);
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_IndexError, "Source position outside table boundaries.");
        }

        return NULL;
    }

    if (source_pos < 0)
    {
        source_pos += size;
    }

    if (length < 0)
    {
        length = size < destination_size ? size : destination_size;
    }

    if (length > size - source_pos)
    {
        length = size - source_pos;
    }

    if (length > destination_size - destination_pos)
    {
        length = destination_size - destination_pos;
    }

    asig_table_copy(&self->dsp.table, source->core, source_pos, destination_pos, length);
    Py_DECREF(source);
    Py_RETURN_NONE;
}

static PyObject *DataTable_arithmetic(DataTable *self, PyObject *arg, asig_table_operation operation)
{
    if (PyNumber_Check(arg))
    {
        double scalar = PyFloat_AsDouble(arg);
        if (PyErr_Occurred())
        {
            return NULL;
        }

        asig_table_arithmetic(&self->dsp.table, NULL, 0, scalar, operation);
    }
    else if (PyList_Check(arg))
    {
        if (PyList_GET_SIZE(arg) == 0)
        {
            Py_RETURN_NONE;
        }

        Py_ssize_t size = PyList_GET_SIZE(arg);
        double *values = PyMem_Malloc((size_t)size * sizeof(*values));
        if (!values)
        {
            return PyErr_NoMemory();
        }

        for (Py_ssize_t i = 0; i < size; i++)
        {
            values[i] = PyFloat_AsDouble(PyList_GET_ITEM(arg, i));
            if (PyErr_Occurred())
            {
                PyMem_Free(values);
                return NULL;
            }
        }

        asig_table_arithmetic_values(&self->dsp.table, values, size, operation);
        PyMem_Free(values);
    }
    else
    {
        TableStream *source = Asig_GetTable(arg);
        if (!source)
        {
            return NULL;
        }

        asig_table_arithmetic(&self->dsp.table, source->core->data, source->core->size, 0, operation);
        Py_DECREF(source);
    }

    Py_RETURN_NONE;
}

static PyObject *DataTable_add(DataTable *self, PyObject *arg)
{
    return DataTable_arithmetic(self, arg, ASIG_TABLE_ADD);
}

static PyObject *DataTable_sub(DataTable *self, PyObject *arg)
{
    return DataTable_arithmetic(self, arg, ASIG_TABLE_SUB);
}

static PyObject *DataTable_mul(DataTable *self, PyObject *arg)
{
    return DataTable_arithmetic(self, arg, ASIG_TABLE_MUL);
}

static PyObject *DataTable_div(DataTable *self, PyObject *arg)
{
    return DataTable_arithmetic(self, arg, ASIG_TABLE_DIV);
}

static PyMemberDef DataTable_members[] =
{
    {"server", T_OBJECT_EX, offsetof(DataTable, server), 0, "Pyo server."},
    {"tablestream", T_OBJECT_EX, offsetof(DataTable, tablestream), 0, "Table stream object."},
    {NULL}  /* Sentinel */
};

static PyMethodDef DataTable_methods[] =
{
    {"getServer", (PyCFunction)DataTable_getServer, METH_NOARGS, "Returns server object."},
    {"copy", (PyCFunction)DataTable_copy, METH_O, "Copy data from table given in argument."},
    {"copyData", (PyCFunction)DataTable_copyData, METH_VARARGS | METH_KEYWORDS, "Copy data from table given in argument."},
    {"rotate", (PyCFunction)DataTable_rotate, METH_VARARGS | METH_KEYWORDS, "Rotate table around position as argument."},
    {"setTable", (PyCFunction)DataTable_setTable, METH_O, "Sets the table content from a list of floats (must be the same size as the object size)."},
    {"getTable", (PyCFunction)DataTable_getTable, METH_NOARGS, "Returns a list of table samples."},
    {"getViewTable", (PyCFunction)DataTable_getViewTable, METH_VARARGS | METH_KEYWORDS, "Returns a list of pixel coordinates for drawing the table."},
    {"getTableStream", (PyCFunction)DataTable_getTableStream, METH_NOARGS, "Returns table stream object created by this table."},
    {"setData", (PyCFunction)DataTable_setData, METH_O, "Sets the table from samples in a text file."},
    {"normalize", (PyCFunction)DataTable_normalize, METH_VARARGS | METH_KEYWORDS, "Normalize table samples"},
    {"reset", (PyCFunction)DataTable_reset, METH_NOARGS, "Resets table samples to 0.0"},
    {"removeDC", (PyCFunction)DataTable_removeDC, METH_NOARGS, "Filter out DC offset from the table's data."},
    {"reverse", (PyCFunction)DataTable_reverse, METH_NOARGS, "Reverse the table's data."},
    {"invert", (PyCFunction)DataTable_invert, METH_NOARGS, "Reverse the table's data in amplitude."},
    {"rectify", (PyCFunction)DataTable_rectify, METH_NOARGS, "Positive rectification of the table's data."},
    {"bipolarGain", (PyCFunction)DataTable_bipolarGain, METH_VARARGS | METH_KEYWORDS, "Apply different amp values to positive and negative samples."},
    {"lowpass", (PyCFunction)DataTable_lowpass, METH_VARARGS | METH_KEYWORDS, "Apply a one-pole lowpass filter on table's samples."},
    {"fadein", (PyCFunction)DataTable_fadein, METH_VARARGS | METH_KEYWORDS, "Apply a gradual increase in the level of the table's samples."},
    {"fadeout", (PyCFunction)DataTable_fadeout, METH_VARARGS | METH_KEYWORDS, "Apply a gradual decrease in the level of the table's samples."},
    {"pow", (PyCFunction)DataTable_pow, METH_VARARGS | METH_KEYWORDS, "Apply a power function on each sample in the table."},
    {"put", (PyCFunction)DataTable_put, METH_VARARGS | METH_KEYWORDS, "Puts a value at specified position in the table."},
    {"get", (PyCFunction)DataTable_get, METH_VARARGS | METH_KEYWORDS, "Gets the value at specified position in the table."},
    {"getSize", (PyCFunction)DataTable_getSize, METH_NOARGS, "Return the size of the table in samples."},
    {"getRate", (PyCFunction)DataTable_getRate, METH_NOARGS, "Return the frequency (in cps) that reads the sound without pitch transposition."},
    {"add", (PyCFunction)DataTable_add, METH_O, "Performs table addition."},
    {"sub", (PyCFunction)DataTable_sub, METH_O, "Performs table substraction."},
    {"mul", (PyCFunction)DataTable_mul, METH_O, "Performs table multiplication."},
    {"div", (PyCFunction)DataTable_div, METH_O, "Performs table division."},
    {NULL}  /* Sentinel */
};

static PyType_Slot DataTableType_slots[] =
{
    {Py_tp_dealloc, DataTable_dealloc},
    {Py_tp_doc, "DataTable objects. Generates an empty table."},
    {Py_tp_traverse, DataTable_traverse},
    {Py_tp_clear, DataTable_clear},
    {Py_tp_methods, DataTable_methods},
    {Py_tp_members, DataTable_members},
    {Py_tp_new, DataTable_new},
    {0, NULL}
};

static PyType_Spec DataTableType_spec =
{
    "_pyo.DataTable_base",
    sizeof(DataTable),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    DataTableType_slots
};

PyTypeObject *
PyoCreateDataTableType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &DataTableType_spec, NULL);
}

/***********************/
/* AtanTable structure */
/***********************/
/* Python ownership adapter for AtanTable. */
typedef struct
{
    AsigTableOwner owner;
    asig_atan_table dsp;
} AtanTable;

static void AtanTable_generate(AtanTable *self)
{
    Table_nativeStatus(asig_atan_table_generate(&self->dsp));
}

static int AtanTable_traverse(AtanTable *self, visitproc visit, void *arg)
{
    Py_VISIT(self->owner.server);
    Py_VISIT(self->owner.tablestream);

    return 0;
}

static int AtanTable_clear(AtanTable *self)
{
    AsigTableOwner_detach(&self->owner);
    asig_atan_table_destroy(&self->dsp);

    return 0;
}

static void AtanTable_dealloc(AtanTable *self)
{
    pyo_GC_UNTRACK(self);
    AtanTable_clear(self);
    Py_TYPE(self)->tp_free((PyObject*)self);
}

static PyObject *AtanTable_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    Py_ssize_t size;

    AtanTable *self;
    self = (AtanTable *)type->tp_alloc(type, 0);
    if (self == NULL)
    {
        return NULL;
    }

    size = 8192;
    self->dsp.slope = 0.5;

    static char *kwlist[] = {"slope", "size", NULL};

    if (! PyArg_ParseTupleAndKeywords(args, kwds, TYPE_F_N, kwlist, &self->dsp.slope, &size))
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_atan_table controls = self->dsp;
    double sampling_rate = asig_server_get_sample_rate(&((Server *)PyServer_get_server())->dsp);
    if (Table_nativeStatus(asig_atan_table_init(&self->dsp, (size_t)size, sampling_rate, NULL)) < 0 ||
        AsigTableOwner_bind(&self->owner, &self->dsp.storage) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->dsp.slope = controls.slope;

    self->owner.minimum_size = 2;
    self->owner.maximum_size = INT_MAX / 2;

    AtanTable_generate(self);

    if (PyErr_Occurred())
    {
        Py_DECREF(self);
        return NULL;
    }

    return (PyObject *)self;
}

static PyObject *
AtanTable_setSlope(AtanTable *self, PyObject *value)
{

    if (! PyNumber_Check(value))
    {
        PyErr_SetString(PyExc_TypeError, "The slope attribute value must be a number.");
        return PyLong_FromLong(-1);
    }

    self->dsp.slope = PyFloat_AsDouble(value);

    if (self->dsp.slope < 0.0)
    {
        self->dsp.slope = 0.0;
    }
    else if (self->dsp.slope > 1.0)
    {
        self->dsp.slope = 1.0;
    }

    AtanTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *AtanTable_setSize(AtanTable *self, PyObject *value)
{
    Py_ssize_t size = PyLong_AsSsize_t(value);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (size < 2 || size > INT_MAX / 2)
    {
        PyErr_SetString(PyExc_ValueError, "Table size must be between 2 and INT_MAX / 2.");
        return NULL;
    }

    if (TableStream_checkResize(self->owner.tablestream) < 0)
    {
        return NULL;
    }

    asig_status status = asig_data_table_resize(&self->dsp.storage, (size_t)size);
    if (Table_nativeStatus(status) < 0)
    {
        return NULL;
    }

    AtanTable_generate(self);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Python type metadata for AtanTable_members. */
static PyMemberDef AtanTable_members[] =
{
    {"server", T_OBJECT_EX, offsetof(AtanTable, owner.server), READONLY, "Pyo server."},
    {"tablestream", T_OBJECT_EX, offsetof(AtanTable, owner.tablestream), READONLY, "Table stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for AtanTable_methods. */
static PyMethodDef AtanTable_methods[] =
{
    {"getServer", (PyCFunction)AsigTableOwner_getServer, METH_NOARGS, "Returns server object."},
    {"copy", (PyCFunction)AsigTableOwner_copy, METH_O, "Copy data from table given in argument."},
    {"copyData", (PyCFunction)AsigTableOwner_copyData, METH_VARARGS | METH_KEYWORDS, "Copy data from table given in argument."},
    {"rotate", (PyCFunction)AsigTableOwner_rotate, METH_VARARGS | METH_KEYWORDS, "Rotate table around position as argument."},
    {"setTable", (PyCFunction)AsigTableOwner_setTable, METH_O, "Sets the table content from a list of floats (must be the same size as the object size)."},
    {"getTable", (PyCFunction)AsigTableOwner_getTable, METH_NOARGS, "Returns a list of table samples."},
    {
        "getViewTable", (PyCFunction)AsigTableOwner_getViewTable, METH_VARARGS | METH_KEYWORDS, "Returns a list of pixel coordinates for drawing the table."
    }
    ,
    {"getTableStream", (PyCFunction)AsigTableOwner_getTableStream, METH_NOARGS, "Returns table stream object created by this table."},
    {"setData", (PyCFunction)AsigTableOwner_setData, METH_O, "Sets the table from samples in a text file."},
    {"normalize", (PyCFunction)AsigTableOwner_normalize, METH_VARARGS | METH_KEYWORDS, "Normalize table samples"},
    {"reset", (PyCFunction)AsigTableOwner_reset, METH_NOARGS, "Resets table samples to 0.0"},
    {"removeDC", (PyCFunction)AsigTableOwner_removeDC, METH_NOARGS, "Filter out DC offset from the table's data."},
    {"reverse", (PyCFunction)AsigTableOwner_reverse, METH_NOARGS, "Reverse the table's data."},
    {"invert", (PyCFunction)AsigTableOwner_invert, METH_NOARGS, "Reverse the table's data in amplitude."},
    {"rectify", (PyCFunction)AsigTableOwner_rectify, METH_NOARGS, "Positive rectification of the table's data."},
    {"bipolarGain", (PyCFunction)AsigTableOwner_bipolarGain, METH_VARARGS | METH_KEYWORDS, "Apply different amp values to positive and negative samples."},
    {"lowpass", (PyCFunction)AsigTableOwner_lowpass, METH_VARARGS | METH_KEYWORDS, "Apply a one-pole lowpass filter on table's samples."},
    {"fadein", (PyCFunction)AsigTableOwner_fadein, METH_VARARGS | METH_KEYWORDS, "Apply a gradual increase in the level of the table's samples."},
    {"fadeout", (PyCFunction)AsigTableOwner_fadeout, METH_VARARGS | METH_KEYWORDS, "Apply a gradual decrease in the level of the table's samples."},
    {"pow", (PyCFunction)AsigTableOwner_pow, METH_VARARGS | METH_KEYWORDS, "Apply a power function on each sample in the table."},
    {"setSize", (PyCFunction)AtanTable_setSize, METH_O, "Sets the size of the table in samples"},
    {"getSize", (PyCFunction)AsigTableOwner_getSize, METH_NOARGS, "Return the size of the table in samples"},
    {"getRate", (PyCFunction)AsigTableOwner_getRate, METH_NOARGS, "Return the frequency (in cps) that reads the table without pitch transposition."},
    {"setSlope", (PyCFunction)AtanTable_setSlope, METH_O, "Sets the slope of the atan function."},
    {"put", (PyCFunction)AsigTableOwner_put, METH_VARARGS | METH_KEYWORDS, "Puts a value at specified position in the table."},
    {"get", (PyCFunction)AsigTableOwner_get, METH_VARARGS | METH_KEYWORDS, "Gets the value at specified position in the table."},
    {"add", (PyCFunction)AsigTableOwner_add, METH_O, "Performs table addition."},
    {"sub", (PyCFunction)AsigTableOwner_sub, METH_O, "Performs table substraction."},
    {"mul", (PyCFunction)AsigTableOwner_mul, METH_O, "Performs table multiplication."},
    {"div", (PyCFunction)AsigTableOwner_div, METH_O, "Performs table division."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for AtanTableType_slots. */
static PyType_Slot AtanTableType_slots[] =
{
    {Py_tp_dealloc, AtanTable_dealloc},
    {Py_tp_doc, "AtanTable objects. Generates a table filled with a sinc function."},
    {Py_tp_traverse, AtanTable_traverse},
    {Py_tp_clear, AtanTable_clear},
    {Py_tp_methods, AtanTable_methods},
    {Py_tp_members, AtanTable_members},
    {Py_tp_new, AtanTable_new},
    {0, NULL}
};

/* Python type metadata for AtanTableType_spec. */
static PyType_Spec AtanTableType_spec =
{
    "_pyo.AtanTable_base",
    sizeof(AtanTable),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    AtanTableType_slots
};

PyTypeObject *
PyoCreateAtanTableType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &AtanTableType_spec, NULL);
}

/***********************/
/* PadSynthTable structure */
/***********************/
/* Python ownership adapter for PadSynthTable. */
typedef struct
{
    AsigTableOwner owner;
    asig_pad_synth_table dsp;
} PadSynthTable;

static int PadSynthTable_traverse(PadSynthTable *self, visitproc visit, void *arg)
{
    Py_VISIT(self->owner.server);
    Py_VISIT(self->owner.tablestream);

    return 0;
}

static int PadSynthTable_clear(PadSynthTable *self)
{
    AsigTableOwner_detach(&self->owner);
    asig_pad_synth_table_destroy(&self->dsp);

    return 0;
}

static void PadSynthTable_dealloc(PadSynthTable *self)
{
    pyo_GC_UNTRACK(self);
    PadSynthTable_clear(self);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

/* Resize concrete storage without bypassing native owner metadata. */
static asig_status PadSynthTable_resize(void *object, size_t size)
{

    return asig_pad_synth_table_set_size(object, size);
}

static PyObject *PadSynthTable_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    MYFLT basefreq = 440, spread = 1, bw = 50, bwscl = 1, damp = .7;
    int nharms = 64;
    Py_ssize_t size = 262144;
    static char *keywords[] = {"basefreq", "spread", "bw", "bwscl", "nharms", "damp", "size", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        TYPE__FFFFIFN,
        keywords,
        &basefreq,
        &spread,
        &bw,
        &bwscl,
        &nharms,
        &damp,
        &size
    ))
    {
        return NULL;
    }

    size_t rounded = 8;
    while (rounded < (size_t)size && rounded < (size_t)INT_MAX / 2)
    {
        rounded *= 2;
    }

    if (size <= 0 || (size_t)size > rounded)
    {
        PyErr_SetString(PyExc_ValueError, "Invalid PadSynth table size.");
        return NULL;
    }

    PadSynthTable *self = (PadSynthTable *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    double rate = asig_server_get_sample_rate(&((Server *)PyServer_get_server())->dsp);
    if (Table_nativeStatus(asig_pad_synth_table_init(&self->dsp, rounded, rate, NULL)) < 0 ||
        AsigTableOwner_bind(&self->owner, &self->dsp.storage) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->dsp.basefreq = basefreq;
    self->dsp.spread = spread;
    self->dsp.bw = bw;
    self->dsp.bwscl = bwscl;
    self->dsp.nharms = nharms;
    self->dsp.damp = damp;
    srand((unsigned)time(NULL));
    if (Table_nativeStatus(asig_pad_synth_table_generate(&self->dsp)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->owner.resize = PadSynthTable_resize;
    self->owner.object = &self->dsp;

    return (PyObject *)self;
}

static PyObject *PadSynthTable_setBaseFreq(PadSynthTable *self, PyObject *args, PyObject *kwds)
{
    MYFLT value;
    int generate = 1;
    static char *keywords[] = {"basefreq", "generate", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_F_I, keywords, &value, &generate))
    {
        return NULL;
    }

    if (!isfinite(value) || value <= 0)
    {
        PyErr_SetString(PyExc_ValueError, "Invalid PadSynth generation control.");
        return NULL;
    }

    MYFLT previous = self->dsp.basefreq;
    self->dsp.basefreq = value;
    if (generate && Table_nativeStatus(asig_pad_synth_table_generate(&self->dsp)) < 0)
    {
        self->dsp.basefreq = previous;
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *PadSynthTable_setSpread(PadSynthTable *self, PyObject *args, PyObject *kwds)
{
    MYFLT value;
    int generate = 1;
    static char *keywords[] = {"spread", "generate", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_F_I, keywords, &value, &generate))
    {
        return NULL;
    }

    if (!isfinite(value))
    {
        PyErr_SetString(PyExc_ValueError, "Invalid PadSynth generation control.");
        return NULL;
    }

    MYFLT previous = self->dsp.spread;
    self->dsp.spread = value;
    if (generate && Table_nativeStatus(asig_pad_synth_table_generate(&self->dsp)) < 0)
    {
        self->dsp.spread = previous;
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *PadSynthTable_setBw(PadSynthTable *self, PyObject *args, PyObject *kwds)
{
    MYFLT value;
    int generate = 1;
    static char *keywords[] = {"bw", "generate", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_F_I, keywords, &value, &generate))
    {
        return NULL;
    }

    if (!isfinite(value) || value <= 0)
    {
        PyErr_SetString(PyExc_ValueError, "Invalid PadSynth generation control.");
        return NULL;
    }

    MYFLT previous = self->dsp.bw;
    self->dsp.bw = value;
    if (generate && Table_nativeStatus(asig_pad_synth_table_generate(&self->dsp)) < 0)
    {
        self->dsp.bw = previous;
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *PadSynthTable_setBwScl(PadSynthTable *self, PyObject *args, PyObject *kwds)
{
    MYFLT value;
    int generate = 1;
    static char *keywords[] = {"bwscl", "generate", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_F_I, keywords, &value, &generate))
    {
        return NULL;
    }

    if (!isfinite(value))
    {
        PyErr_SetString(PyExc_ValueError, "Invalid PadSynth generation control.");
        return NULL;
    }

    MYFLT previous = self->dsp.bwscl;
    self->dsp.bwscl = value;
    if (generate && Table_nativeStatus(asig_pad_synth_table_generate(&self->dsp)) < 0)
    {
        self->dsp.bwscl = previous;
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *PadSynthTable_setNharms(PadSynthTable *self, PyObject *args, PyObject *kwds)
{
    int value;
    int generate = 1;
    static char *keywords[] = {"nharms", "generate", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "i|i", keywords, &value, &generate))
    {
        return NULL;
    }

    if (value < 1)
    {
        PyErr_SetString(PyExc_ValueError, "Invalid PadSynth generation control.");
        return NULL;
    }

    int previous = self->dsp.nharms;
    self->dsp.nharms = value;
    if (generate && Table_nativeStatus(asig_pad_synth_table_generate(&self->dsp)) < 0)
    {
        self->dsp.nharms = previous;
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *PadSynthTable_setDamp(PadSynthTable *self, PyObject *args, PyObject *kwds)
{
    MYFLT value;
    int generate = 1;
    static char *keywords[] = {"damp", "generate", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_F_I, keywords, &value, &generate))
    {
        return NULL;
    }

    if (!isfinite(value))
    {
        PyErr_SetString(PyExc_ValueError, "Invalid PadSynth generation control.");
        return NULL;
    }

    MYFLT previous = self->dsp.damp;
    self->dsp.damp = value;
    if (generate && Table_nativeStatus(asig_pad_synth_table_generate(&self->dsp)) < 0)
    {
        self->dsp.damp = previous;
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *PadSynthTable_setSize(PadSynthTable *self, PyObject *args, PyObject *kwds)
{
    Py_ssize_t size;
    int generate = 1;
    static char *keywords[] = {"size", "generate", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "n|i", keywords, &size, &generate))
    {
        return NULL;
    }

    size_t rounded = 8;
    while (rounded < (size_t)size && rounded < (size_t)INT_MAX / 2)
    {
        rounded *= 2;
    }

    if (size <= 0 || (size_t)size > rounded)
    {
        PyErr_SetString(PyExc_ValueError, "Invalid PadSynth table size.");
        return NULL;
    }

    if (TableStream_checkResize(self->owner.tablestream) < 0 ||
        Table_nativeStatus(asig_pad_synth_table_set_size(&self->dsp, rounded)) < 0)
    {
        return NULL;
    }

    if (generate && Table_nativeStatus(asig_pad_synth_table_generate(&self->dsp)) < 0)
    {
        return NULL;
    }

    if (PyErr_Occurred())
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Python type metadata for PadSynthTable_members. */
static PyMemberDef PadSynthTable_members[] =
{
    {"server", T_OBJECT_EX, offsetof(PadSynthTable, owner.server), READONLY, "Pyo server."},
    {"tablestream", T_OBJECT_EX, offsetof(PadSynthTable, owner.tablestream), READONLY, "Table stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for PadSynthTable_methods. */
static PyMethodDef PadSynthTable_methods[] =
{
    {"getServer", (PyCFunction)AsigTableOwner_getServer, METH_NOARGS, "Returns server object."},
    {"copy", (PyCFunction)AsigTableOwner_copy, METH_O, "Copy data from table given in argument."},
    {"copyData", (PyCFunction)AsigTableOwner_copyData, METH_VARARGS | METH_KEYWORDS, "Copy data from table given in argument."},
    {"rotate", (PyCFunction)AsigTableOwner_rotate, METH_VARARGS | METH_KEYWORDS, "Rotate table around position as argument."},
    {"setTable", (PyCFunction)AsigTableOwner_setTable, METH_O, "Sets the table content from a list of floats (must be the same size as the object size)."},
    {"getTable", (PyCFunction)AsigTableOwner_getTable, METH_NOARGS, "Returns a list of table samples."},
    {
        "getViewTable", (PyCFunction)AsigTableOwner_getViewTable, METH_VARARGS | METH_KEYWORDS, "Returns a list of pixel coordinates for drawing the table."
    }
    ,
    {"getTableStream", (PyCFunction)AsigTableOwner_getTableStream, METH_NOARGS, "Returns table stream object created by this table."},
    {"setData", (PyCFunction)AsigTableOwner_setData, METH_O, "Sets the table from samples in a text file."},
    {"normalize", (PyCFunction)AsigTableOwner_normalize, METH_VARARGS | METH_KEYWORDS, "Normalize table samples"},
    {"reset", (PyCFunction)AsigTableOwner_reset, METH_NOARGS, "Resets table samples to 0.0"},
    {"removeDC", (PyCFunction)AsigTableOwner_removeDC, METH_NOARGS, "Filter out DC offset from the table's data."},
    {"reverse", (PyCFunction)AsigTableOwner_reverse, METH_NOARGS, "Reverse the table's data."},
    {"invert", (PyCFunction)AsigTableOwner_invert, METH_NOARGS, "Reverse the table's data in amplitude."},
    {"rectify", (PyCFunction)AsigTableOwner_rectify, METH_NOARGS, "Positive rectification of the table's data."},
    {"bipolarGain", (PyCFunction)AsigTableOwner_bipolarGain, METH_VARARGS | METH_KEYWORDS, "Apply different amp values to positive and negative samples."},
    {"lowpass", (PyCFunction)AsigTableOwner_lowpass, METH_VARARGS | METH_KEYWORDS, "Apply a one-pole lowpass filter on table's samples."},
    {"fadein", (PyCFunction)AsigTableOwner_fadein, METH_VARARGS | METH_KEYWORDS, "Apply a gradual increase in the level of the table's samples."},
    {"fadeout", (PyCFunction)AsigTableOwner_fadeout, METH_VARARGS | METH_KEYWORDS, "Apply a gradual decrease in the level of the table's samples."},
    {"pow", (PyCFunction)AsigTableOwner_pow, METH_VARARGS | METH_KEYWORDS, "Apply a power function on each sample in the table."},
    {"getSize", (PyCFunction)AsigTableOwner_getSize, METH_NOARGS, "Return the size of the table in samples"},
    {"getRate", (PyCFunction)AsigTableOwner_getRate, METH_NOARGS, "Return the frequency (in cps) that reads the table without pitch transposition."},
    {"setBaseFreq", (PyCFunction)PadSynthTable_setBaseFreq, METH_VARARGS | METH_KEYWORDS, "Sets the base frequency in hertz."},
    {"setSpread", (PyCFunction)PadSynthTable_setSpread, METH_VARARGS | METH_KEYWORDS, "Sets the frequency spreading factor."},
    {"setBw", (PyCFunction)PadSynthTable_setBw, METH_VARARGS | METH_KEYWORDS, "Sets the bandwitdh of the first harmonic in cents."},
    {"setBwScl", (PyCFunction)PadSynthTable_setBwScl, METH_VARARGS | METH_KEYWORDS, "Sets the bandwitdh scaling factor."},
    {"setNharms", (PyCFunction)PadSynthTable_setNharms, METH_VARARGS | METH_KEYWORDS, "Sets the number of harmonics."},
    {"setDamp", (PyCFunction)PadSynthTable_setDamp, METH_VARARGS | METH_KEYWORDS, "Sets the damping factor."},
    {"setSize", (PyCFunction)PadSynthTable_setSize, METH_VARARGS | METH_KEYWORDS, "Sets the size of the table in samples"},
    {"put", (PyCFunction)AsigTableOwner_put, METH_VARARGS | METH_KEYWORDS, "Puts a value at specified position in the table."},
    {"get", (PyCFunction)AsigTableOwner_get, METH_VARARGS | METH_KEYWORDS, "Gets the value at specified position in the table."},
    {"add", (PyCFunction)AsigTableOwner_add, METH_O, "Performs table addition."},
    {"sub", (PyCFunction)AsigTableOwner_sub, METH_O, "Performs table substraction."},
    {"mul", (PyCFunction)AsigTableOwner_mul, METH_O, "Performs table multiplication."},
    {"div", (PyCFunction)AsigTableOwner_div, METH_O, "Performs table division."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for PadSynthTableType_slots. */
static PyType_Slot PadSynthTableType_slots[] =
{
    {Py_tp_dealloc, PadSynthTable_dealloc},
    {Py_tp_doc, "PadSynthTable objects. Generates a table filled with a sinc function."},
    {Py_tp_traverse, PadSynthTable_traverse},
    {Py_tp_clear, PadSynthTable_clear},
    {Py_tp_methods, PadSynthTable_methods},
    {Py_tp_members, PadSynthTable_members},
    {Py_tp_new, PadSynthTable_new},
    {0, NULL}
};

/* Python type metadata for PadSynthTableType_spec. */
static PyType_Spec PadSynthTableType_spec =
{
    "_pyo.PadSynthTable_base",
    sizeof(PadSynthTable),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    PadSynthTableType_slots
};

PyTypeObject *
PyoCreatePadSynthTableType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &PadSynthTableType_spec, NULL);
}

/******************************/
/* TableRec object definition */
/******************************/
/* Python ownership around native TableRec state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    TableStream *table;
    TriggerStream *trig_stream;
    asig_table_rec dsp;
} TableRec;

static void TableRec_compute_next_data_frame(TableRec *self)
{
    asig_table_rec_process(&self->dsp);
}

static int TableRec_traverse(TableRec *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->table);
    Py_VISIT(self->trig_stream);

    return 0;
}

static int TableRec_clear(TableRec *self)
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

    asig_table_rec_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Py_CLEAR(self->input);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->table);
    Py_CLEAR(self->trig_stream);

    return 0;
}

static void TableRec_dealloc(TableRec *self)
{
    pyo_GC_UNTRACK(self);
    TableRec_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *TableRec_setTable(TableRec *self, PyObject *arg)
{
    TableStream *table = Asig_GetTable(arg);
    if (!table)
    {
        return NULL;
    }

    if (Table_nativeStatus(asig_table_rec_set_table(&self->dsp, table->core)) < 0)
    {
        Py_DECREF(table);
        return NULL;
    }

    Py_XSETREF(self->table, table);
    Py_RETURN_NONE;
}

static PyObject *TableRec_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *table;
    MYFLT fade_time = 0;
    static char *keywords[] = {"input", "table", "fadetime", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_OO_F, keywords, &input, &table, &fade_time))
    {
        return NULL;
    }

    TableRec *self = (TableRec *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP

    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    self->input_stream = Asig_GetStream(input, frames);
    self->table = Asig_GetTable(table);
    if (!self->input_stream || !self->table)
    {
        Py_DECREF(self);
        return NULL;
    }

    Py_INCREF(input);
    self->input = input;
    asig_status status = asig_table_rec_init(
        &self->dsp,
        asig_server_get_sample_rate(server),
        frames,
        self->table->core,
        self->input_stream->core,
        fade_time,
        NULL
    );
    if (Table_nativeStatus(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    MAKE_NEW_TRIGGER_STREAM(self->trig_stream, PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM), NULL);
    TriggerStream_setData(self->trig_stream, self->dsp.triggers);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TableRec_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

static PyObject *TableRec_getServer(TableRec *self)
{
    GET_SERVER
}

static PyObject *TableRec_getStream(TableRec *self)
{
    GET_STREAM
}

static PyObject *TableRec_getTriggerStream(TableRec *self)
{
    GET_TRIGGER_STREAM
}

static PyObject *TableRec_play(TableRec *self, PyObject *args, PyObject *kwds)
{
    asig_table_rec_reset(&self->dsp);

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *TableRec_stop(TableRec *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Stop(&self->dsp.base, args, kwds);
    if (result && !self->dsp.base.stream.active)
    {
        for (int i = 0; i < self->dsp.base.bufsize; i++)
        {
            self->dsp.time[i] = self->dsp.pointer;
        }
    }

    return result;
}

/* Python type metadata for TableRec_members. */
static PyMemberDef TableRec_members[] =
{
    {"server", T_OBJECT_EX, offsetof(TableRec, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(TableRec, stream), READONLY, "Stream object."},
    {"trig_stream", T_OBJECT_EX, offsetof(TableRec, trig_stream), READONLY, "Trigger Stream object."},
    {"input", T_OBJECT_EX, offsetof(TableRec, input), READONLY, "Input sound object."},
    {"table", T_OBJECT_EX, offsetof(TableRec, table), READONLY, "Table to record in."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TableRec_methods. */
static PyMethodDef TableRec_methods[] =
{
    {"getServer", (PyCFunction)TableRec_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TableRec_getStream, METH_NOARGS, "Returns stream object."},
    {"_getTriggerStream", (PyCFunction)TableRec_getTriggerStream, METH_NOARGS, "Returns trigger stream object."},
    {"setTable", (PyCFunction)TableRec_setTable, METH_O, "Sets a new table."},
    {"play", (PyCFunction)TableRec_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)TableRec_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TableRecType_slots. */
static PyType_Slot TableRecType_slots[] =
{
    {Py_tp_dealloc, TableRec_dealloc},
    {Py_tp_doc, "TableRec objects. Record audio input in a table object."},
    {Py_tp_traverse, TableRec_traverse},
    {Py_tp_clear, TableRec_clear},
    {Py_tp_methods, TableRec_methods},
    {Py_tp_members, TableRec_members},
    {Py_tp_new, TableRec_new},
    {0, NULL}
};

/* Python type metadata for TableRecType_spec. */
static PyType_Spec TableRecType_spec =
{
    "_pyo.TableRec_base",
    sizeof(TableRec),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TableRecType_slots
};

PyTypeObject *
PyoCreateTableRecType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TableRecType_spec, NULL);
}

/* Python parameter/callback owners and concrete native TableRecTimeStream state. */
typedef struct
{
    asig_audio_HEAD
    TableRec *main_player;
    asig_table_rec_time_stream dsp;
} TableRecTimeStream;

static void TableRecTimeStream_compute(TableRecTimeStream *self)
{
    asig_table_rec_time_stream_process(&self->dsp);
}

static int TableRecTimeStream_traverse(TableRecTimeStream *self, visitproc visit, void *arg)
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

static int TableRecTimeStream_clear(TableRecTimeStream *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_table_rec_time_stream_destroy(&self->dsp);
    Py_CLEAR(self->main_player);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void TableRecTimeStream_dealloc(TableRecTimeStream *self)
{
    pyo_GC_UNTRACK(self);
    TableRecTimeStream_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *TableRecTimeStream_getServer(TableRecTimeStream *self)
{
    GET_SERVER
}

static PyObject *TableRecTimeStream_getStream(TableRecTimeStream *self)
{
    GET_STREAM
}

static PyObject *TableRecTimeStream_play(TableRecTimeStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject *TableRecTimeStream_stop(TableRecTimeStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject *TableRecTimeStream_setMul(TableRecTimeStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *TableRecTimeStream_setAdd(TableRecTimeStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *TableRecTimeStream_setDiv(TableRecTimeStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *TableRecTimeStream_setSub(TableRecTimeStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *TableRecTimeStream_multiply(TableRecTimeStream *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *TableRecTimeStream_add(TableRecTimeStream *self, PyObject *arg)
{
    ADD
}

static PyObject *TableRecTimeStream_sub(TableRecTimeStream *self, PyObject *arg)
{
    SUB
}

static PyObject *TableRecTimeStream_div(TableRecTimeStream *self, PyObject *arg)
{
    DIV
}

static PyObject *TableRecTimeStream_inplace_multiply(TableRecTimeStream *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *TableRecTimeStream_inplace_add(TableRecTimeStream *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *TableRecTimeStream_inplace_sub(TableRecTimeStream *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *TableRecTimeStream_inplace_div(TableRecTimeStream *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *TableRecTimeStream_get_mul(TableRecTimeStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int TableRecTimeStream_set_mul(TableRecTimeStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TableRecTimeStream_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TableRecTimeStream_get_add(TableRecTimeStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int TableRecTimeStream_set_add(TableRecTimeStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TableRecTimeStream_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TableRecTimeStream_out(TableRecTimeStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject *TableRecTimeStream_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *source;
    static char *keywords[] = {"mainPlayer", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O", keywords, &source))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(source, PyoType_GetCurrent(PYO_RUNTIME_TYPE_TABLEREC)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a TableRec recorder.");
        return NULL;
    }

    TableRecTimeStream *self = (TableRecTimeStream *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (Table_nativeStatus(
        asig_table_rec_time_stream_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            asig_server_get_buffer_size(server),
            &((TableRec *)source)->dsp,
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Py_INCREF(source);
    self->main_player = (TableRec *)source;
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TableRecTimeStream_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed properties. */
/* Python type metadata for TableRecTimeStream_getset. */
static PyGetSetDef TableRecTimeStream_getset[] = {
    {"mul",(getter)TableRecTimeStream_get_mul,(setter)TableRecTimeStream_set_mul,NULL,NULL},
    {"add",(getter)TableRecTimeStream_get_add,(setter)TableRecTimeStream_set_add,NULL,NULL},
    {NULL}
};

/* Read-only scheduling identities. */
/* Python type metadata for TableRecTimeStream_members. */
static PyMemberDef TableRecTimeStream_members[] = {
    {"server",T_OBJECT_EX,offsetof(TableRecTimeStream,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(TableRecTimeStream,stream),READONLY,"stream."},
    {NULL}
};

/* Public scheduling, control and arithmetic methods. */
/* Python type metadata for TableRecTimeStream_methods. */
static PyMethodDef TableRecTimeStream_methods[] = {
    {"getServer",(PyCFunction)TableRecTimeStream_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)TableRecTimeStream_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)TableRecTimeStream_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)TableRecTimeStream_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"out",(PyCFunction)TableRecTimeStream_out,METH_VARARGS | METH_KEYWORDS,"out."},
    {"setMul",(PyCFunction)TableRecTimeStream_setMul,METH_O,"setMul."},
    {"setAdd",(PyCFunction)TableRecTimeStream_setAdd,METH_O,"setAdd."},
    {"setSub",(PyCFunction)TableRecTimeStream_setSub,METH_O,"setSub."},
    {"setDiv",(PyCFunction)TableRecTimeStream_setDiv,METH_O,"setDiv."},
    {NULL}
};

/* Runtime-specific heap type slots. */
/* Python type metadata for TableRecTimeStreamType_slots. */
static PyType_Slot TableRecTimeStreamType_slots[] = {
    {Py_tp_dealloc,TableRecTimeStream_dealloc},
    {Py_tp_traverse,TableRecTimeStream_traverse},
    {Py_tp_clear,TableRecTimeStream_clear},
    {Py_tp_methods,TableRecTimeStream_methods},
    {Py_tp_members,TableRecTimeStream_members},
    {Py_tp_getset,TableRecTimeStream_getset},
    {Py_tp_new,TableRecTimeStream_new},
    {Py_tp_doc,"TableRecTimeStream native signal adapter."},
    {Py_nb_add,TableRecTimeStream_add},
    {Py_nb_subtract,TableRecTimeStream_sub},
    {Py_nb_multiply,TableRecTimeStream_multiply},
    {Py_nb_true_divide,TableRecTimeStream_div},
    {Py_nb_inplace_add,TableRecTimeStream_inplace_add},
    {Py_nb_inplace_subtract,TableRecTimeStream_inplace_sub},
    {Py_nb_inplace_multiply,TableRecTimeStream_inplace_multiply},
    {Py_nb_inplace_true_divide,TableRecTimeStream_inplace_div},
    {0,NULL}
};

/* Public name and GC ownership flags. */
/* Python type metadata for TableRecTimeStreamType_spec. */
static PyType_Spec TableRecTimeStreamType_spec = {
    "_pyo.TableRecTimeStream_base",
    sizeof(TableRecTimeStream),
    0,
    Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE|Py_TPFLAGS_HAVE_GC,
    TableRecTimeStreamType_slots,
};

PyTypeObject *PyoCreateTableRecTimeStreamType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&TableRecTimeStreamType_spec,NULL);
}

/******************************/
/* TableMorph object definition */
/******************************/
/* Python ownership around native TableMorph state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    TableStream *table;
    PyObject *sources;
    PyObject *source_streams;
    asig_table_morph dsp;
} TableMorph;

static void TableMorph_compute_next_data_frame(TableMorph *self)
{
    asig_table_morph_process(&self->dsp);
}

static int TableMorph_traverse(TableMorph *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->table);
    Py_VISIT(self->sources);
    Py_VISIT(self->source_streams);

    return 0;
}

static int TableMorph_clear(TableMorph *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_table_morph_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Py_CLEAR(self->input);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->table);
    Py_CLEAR(self->sources);
    Py_CLEAR(self->source_streams);

    return 0;
}

static void TableMorph_dealloc(TableMorph *self)
{
    pyo_GC_UNTRACK(self);
    TableMorph_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *TableMorph_setTable(TableMorph *self, PyObject *arg)
{
    TableStream *table = Asig_GetTable(arg);
    if (!table)
    {
        return NULL;
    }

    if (Table_nativeStatus(asig_table_morph_set_table(&self->dsp, table->core)) < 0)
    {
        Py_DECREF(table);
        return NULL;
    }

    Py_XSETREF(self->table, table);
    Py_RETURN_NONE;
}

static PyObject *TableMorph_setSources(TableMorph *self, PyObject *arg)
{
    if (!PyList_Check(arg) || PyList_GET_SIZE(arg) < 2)
    {
        PyErr_SetString(PyExc_ValueError, "TableMorph requires a list of at least two sources.");
        return NULL;
    }

    Py_ssize_t count = PyList_GET_SIZE(arg);
    PyObject *streams = PyList_New(count);
    const asig_table **sources = PyMem_Malloc((size_t)count *sizeof(*sources));
    if (!streams || !sources)
    {
        Py_XDECREF(streams);
        PyMem_Free(sources);
        return PyErr_NoMemory();
    }

    for (Py_ssize_t i = 0; i < count; i++)
    {
        TableStream *table = Asig_GetTable(PyList_GET_ITEM(arg, i));
        if (!table)
        {
            Py_DECREF(streams);
            PyMem_Free(sources);
            return NULL;
        }

        sources[i] = table->core;
        PyList_SET_ITEM(streams, i, (PyObject *)table);
    }

    asig_status status = asig_table_morph_set_sources(&self->dsp, sources, (size_t)count);
    PyMem_Free(sources);
    if (Table_nativeStatus(status) < 0)
    {
        Py_DECREF(streams);
        return NULL;
    }

    Py_INCREF(arg);
    Py_XSETREF(self->sources, arg);
    Py_XSETREF(self->source_streams, streams);
    Py_RETURN_NONE;
}

static PyObject *TableMorph_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *table, *sources;
    static char *keywords[] = {"input", "table", "sources", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OOO", keywords, &input, &table, &sources))
    {
        return NULL;
    }

    TableMorph *self = (TableMorph *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP

    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    self->input_stream = Asig_GetStream(input, frames);
    self->table = Asig_GetTable(table);
    if (!self->input_stream || !self->table)
    {
        Py_DECREF(self);
        return NULL;
    }

    Py_INCREF(input);
    self->input = input;
    const asig_table *temporary[] = {self->table->core, self->table->core};
    asig_status status = asig_table_morph_init(
        &self->dsp,
        asig_server_get_sample_rate(server),
        frames,
        self->table->core,
        self->input_stream->core,
        temporary,
        2,
        NULL
    );
    if (Table_nativeStatus(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    PyObject *result = TableMorph_setSources(self, sources);
    if (!result)
    {
        Py_DECREF(self);
        return NULL;
    }

    Py_DECREF(result);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TableMorph_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

static PyObject *TableMorph_getServer(TableMorph *self)
{
    GET_SERVER
}

static PyObject *TableMorph_getStream(TableMorph *self)
{
    GET_STREAM
}

static PyObject *TableMorph_play(TableMorph *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *TableMorph_stop(TableMorph *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Stop(&self->dsp.base, args, kwds);

    return result;
}

/* Python type metadata for TableMorph_members. */
static PyMemberDef TableMorph_members[] =
{
    {"server", T_OBJECT_EX, offsetof(TableMorph, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(TableMorph, stream), READONLY, "Stream object."},
    {"input", T_OBJECT_EX, offsetof(TableMorph, input), READONLY, "Input sound object."},
    {"table", T_OBJECT_EX, offsetof(TableMorph, table), READONLY, "Table to record in."},
    {"sources", T_OBJECT_EX, offsetof(TableMorph, sources), READONLY, "list of tables to interpolate from."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TableMorph_methods. */
static PyMethodDef TableMorph_methods[] =
{
    {"getServer", (PyCFunction)TableMorph_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TableMorph_getStream, METH_NOARGS, "Returns stream object."},
    {"setTable", (PyCFunction)TableMorph_setTable, METH_O, "Sets a new table."},
    {"setSources", (PyCFunction)TableMorph_setSources, METH_O, "Changes the sources tables."},
    {"play", (PyCFunction)TableMorph_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)TableMorph_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TableMorphType_slots. */
static PyType_Slot TableMorphType_slots[] =
{
    {Py_tp_dealloc, TableMorph_dealloc},
    {Py_tp_doc, "TableMorph objects. Interpolation contents of different table objects."},
    {Py_tp_traverse, TableMorph_traverse},
    {Py_tp_clear, TableMorph_clear},
    {Py_tp_methods, TableMorph_methods},
    {Py_tp_members, TableMorph_members},
    {Py_tp_new, TableMorph_new},
    {0, NULL}
};

/* Python type metadata for TableMorphType_spec. */
static PyType_Spec TableMorphType_spec =
{
    "_pyo.TableMorph_base",
    sizeof(TableMorph),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TableMorphType_slots
};

PyTypeObject *
PyoCreateTableMorphType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TableMorphType_spec, NULL);
}

/******************************/
/* TrigTableRec object definition */
/******************************/
/* Python ownership around native TrigTableRec state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    TableStream *table;
    PyObject *trigger;
    Stream *trigger_stream;
    TriggerStream *trig_stream;
    asig_trig_table_rec dsp;
} TrigTableRec;

static void TrigTableRec_compute_next_data_frame(TrigTableRec *self)
{
    asig_trig_table_rec_process(&self->dsp);
}

static int TrigTableRec_traverse(TrigTableRec *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->table);
    Py_VISIT(self->trigger);
    Py_VISIT(self->trigger_stream);
    Py_VISIT(self->trig_stream);

    return 0;
}

static int TrigTableRec_clear(TrigTableRec *self)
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

    asig_trig_table_rec_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Py_CLEAR(self->input);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->table);
    Py_CLEAR(self->trigger);
    Py_CLEAR(self->trigger_stream);
    Py_CLEAR(self->trig_stream);

    return 0;
}

static void TrigTableRec_dealloc(TrigTableRec *self)
{
    pyo_GC_UNTRACK(self);
    TrigTableRec_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *TrigTableRec_setTable(TrigTableRec *self, PyObject *arg)
{
    TableStream *table = Asig_GetTable(arg);
    if (!table)
    {
        return NULL;
    }

    if (Table_nativeStatus(asig_trig_table_rec_set_table(&self->dsp, table->core)) < 0)
    {
        Py_DECREF(table);
        return NULL;
    }

    Py_XSETREF(self->table, table);
    Py_RETURN_NONE;
}

static PyObject *TrigTableRec_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *table, *trigger;
    MYFLT fade_time = 0;
    static char *keywords[] = {"input", "trig", "table", "fadetime", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_OOO_F, keywords, &input, &trigger, &table, &fade_time))
    {
        return NULL;
    }

    TrigTableRec *self = (TrigTableRec *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP

    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    self->input_stream = Asig_GetStream(input, frames);
    self->table = Asig_GetTable(table);
    self->trigger_stream = Asig_GetStream(trigger, frames);
    if (!self->input_stream || !self->table || !self->trigger_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    Py_INCREF(input);
    self->input = input;
    Py_INCREF(trigger);
    self->trigger = trigger;
    asig_status status = asig_trig_table_rec_init(
        &self->dsp,
        asig_server_get_sample_rate(server),
        frames,
        self->table->core,
        self->input_stream->core,
        self->trigger_stream->core,
        fade_time,
        NULL
    );
    if (Table_nativeStatus(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    MAKE_NEW_TRIGGER_STREAM(self->trig_stream, PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM), NULL);
    TriggerStream_setData(self->trig_stream, self->dsp.triggers);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TrigTableRec_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

static PyObject *TrigTableRec_getServer(TrigTableRec *self)
{
    GET_SERVER
}

static PyObject *TrigTableRec_getStream(TrigTableRec *self)
{
    GET_STREAM
}

static PyObject *TrigTableRec_getTriggerStream(TrigTableRec *self)
{
    GET_TRIGGER_STREAM
}

static PyObject *TrigTableRec_play(TrigTableRec *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *TrigTableRec_stop(TrigTableRec *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Stop(&self->dsp.base, args, kwds);

    return result;
}

/* Python type metadata for TrigTableRec_members. */
static PyMemberDef TrigTableRec_members[] =
{
    {"server", T_OBJECT_EX, offsetof(TrigTableRec, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(TrigTableRec, stream), READONLY, "Stream object."},
    {"trig_stream", T_OBJECT_EX, offsetof(TrigTableRec, trig_stream), READONLY, "Trigger Stream object."},
    {"input", T_OBJECT_EX, offsetof(TrigTableRec, input), READONLY, "Input sound object."},
    {"trigger", T_OBJECT_EX, offsetof(TrigTableRec, trigger), READONLY, "Trigger object."},
    {"table", T_OBJECT_EX, offsetof(TrigTableRec, table), READONLY, "Table to record in."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrigTableRec_methods. */
static PyMethodDef TrigTableRec_methods[] =
{
    {"getServer", (PyCFunction)TrigTableRec_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TrigTableRec_getStream, METH_NOARGS, "Returns stream object."},
    {"_getTriggerStream", (PyCFunction)TrigTableRec_getTriggerStream, METH_NOARGS, "Returns trigger stream object."},
    {"setTable", (PyCFunction)TrigTableRec_setTable, METH_O, "Sets a new table."},
    {"play", (PyCFunction)TrigTableRec_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)TrigTableRec_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrigTableRecType_slots. */
static PyType_Slot TrigTableRecType_slots[] =
{
    {Py_tp_dealloc, TrigTableRec_dealloc},
    {Py_tp_doc, "TrigTableRec objects. Record audio input in a table object."},
    {Py_tp_traverse, TrigTableRec_traverse},
    {Py_tp_clear, TrigTableRec_clear},
    {Py_tp_methods, TrigTableRec_methods},
    {Py_tp_members, TrigTableRec_members},
    {Py_tp_new, TrigTableRec_new},
    {0, NULL}
};

/* Python type metadata for TrigTableRecType_spec. */
static PyType_Spec TrigTableRecType_spec =
{
    "_pyo.TrigTableRec_base",
    sizeof(TrigTableRec),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TrigTableRecType_slots
};

PyTypeObject *
PyoCreateTrigTableRecType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TrigTableRecType_spec, NULL);
}

/* Python parameter/callback owners and concrete native TrigTableRecTimeStream state. */
typedef struct
{
    asig_audio_HEAD
    TrigTableRec *main_player;
    asig_trig_table_rec_time_stream dsp;
} TrigTableRecTimeStream;

static void TrigTableRecTimeStream_compute(TrigTableRecTimeStream *self)
{
    asig_trig_table_rec_time_stream_process(&self->dsp);
}

static int TrigTableRecTimeStream_traverse(TrigTableRecTimeStream *self, visitproc visit, void *arg)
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

static int TrigTableRecTimeStream_clear(TrigTableRecTimeStream *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_trig_table_rec_time_stream_destroy(&self->dsp);
    Py_CLEAR(self->main_player);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void TrigTableRecTimeStream_dealloc(TrigTableRecTimeStream *self)
{
    pyo_GC_UNTRACK(self);
    TrigTableRecTimeStream_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *TrigTableRecTimeStream_getServer(TrigTableRecTimeStream *self)
{
    GET_SERVER
}

static PyObject *TrigTableRecTimeStream_getStream(TrigTableRecTimeStream *self)
{
    GET_STREAM
}

static PyObject *TrigTableRecTimeStream_play(TrigTableRecTimeStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject *TrigTableRecTimeStream_stop(TrigTableRecTimeStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject *TrigTableRecTimeStream_setMul(TrigTableRecTimeStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *TrigTableRecTimeStream_setAdd(TrigTableRecTimeStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *TrigTableRecTimeStream_setDiv(TrigTableRecTimeStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *TrigTableRecTimeStream_setSub(TrigTableRecTimeStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *TrigTableRecTimeStream_multiply(TrigTableRecTimeStream *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *TrigTableRecTimeStream_add(TrigTableRecTimeStream *self, PyObject *arg)
{
    ADD
}

static PyObject *TrigTableRecTimeStream_sub(TrigTableRecTimeStream *self, PyObject *arg)
{
    SUB
}

static PyObject *TrigTableRecTimeStream_div(TrigTableRecTimeStream *self, PyObject *arg)
{
    DIV
}

static PyObject *TrigTableRecTimeStream_inplace_multiply(TrigTableRecTimeStream *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *TrigTableRecTimeStream_inplace_add(TrigTableRecTimeStream *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *TrigTableRecTimeStream_inplace_sub(TrigTableRecTimeStream *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *TrigTableRecTimeStream_inplace_div(TrigTableRecTimeStream *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *TrigTableRecTimeStream_get_mul(TrigTableRecTimeStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int TrigTableRecTimeStream_set_mul(TrigTableRecTimeStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigTableRecTimeStream_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TrigTableRecTimeStream_get_add(TrigTableRecTimeStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int TrigTableRecTimeStream_set_add(TrigTableRecTimeStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrigTableRecTimeStream_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *TrigTableRecTimeStream_out(TrigTableRecTimeStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject *TrigTableRecTimeStream_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *source;
    static char *keywords[] = {"mainPlayer", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O", keywords, &source))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(source, PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGTABLEREC)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected a TrigTableRec recorder.");
        return NULL;
    }

    TrigTableRecTimeStream *self = (TrigTableRecTimeStream *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (Table_nativeStatus(
        asig_trig_table_rec_time_stream_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            asig_server_get_buffer_size(server),
            &((TrigTableRec *)source)->dsp,
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    Py_INCREF(source);
    self->main_player = (TrigTableRec *)source;
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TrigTableRecTimeStream_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed properties. */
/* Python type metadata for TrigTableRecTimeStream_getset. */
static PyGetSetDef TrigTableRecTimeStream_getset[] = {
    {"mul",(getter)TrigTableRecTimeStream_get_mul,(setter)TrigTableRecTimeStream_set_mul,NULL,NULL},
    {"add",(getter)TrigTableRecTimeStream_get_add,(setter)TrigTableRecTimeStream_set_add,NULL,NULL},
    {NULL}
};

/* Read-only scheduling identities. */
/* Python type metadata for TrigTableRecTimeStream_members. */
static PyMemberDef TrigTableRecTimeStream_members[] = {
    {"server",T_OBJECT_EX,offsetof(TrigTableRecTimeStream,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(TrigTableRecTimeStream,stream),READONLY,"stream."},
    {NULL}
};

/* Public scheduling, control and arithmetic methods. */
/* Python type metadata for TrigTableRecTimeStream_methods. */
static PyMethodDef TrigTableRecTimeStream_methods[] = {
    {"getServer",(PyCFunction)TrigTableRecTimeStream_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)TrigTableRecTimeStream_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)TrigTableRecTimeStream_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)TrigTableRecTimeStream_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"out",(PyCFunction)TrigTableRecTimeStream_out,METH_VARARGS | METH_KEYWORDS,"out."},
    {"setMul",(PyCFunction)TrigTableRecTimeStream_setMul,METH_O,"setMul."},
    {"setAdd",(PyCFunction)TrigTableRecTimeStream_setAdd,METH_O,"setAdd."},
    {"setSub",(PyCFunction)TrigTableRecTimeStream_setSub,METH_O,"setSub."},
    {"setDiv",(PyCFunction)TrigTableRecTimeStream_setDiv,METH_O,"setDiv."},
    {NULL}
};

/* Runtime-specific heap type slots. */
/* Python type metadata for TrigTableRecTimeStreamType_slots. */
static PyType_Slot TrigTableRecTimeStreamType_slots[] = {
    {Py_tp_dealloc,TrigTableRecTimeStream_dealloc},
    {Py_tp_traverse,TrigTableRecTimeStream_traverse},
    {Py_tp_clear,TrigTableRecTimeStream_clear},
    {Py_tp_methods,TrigTableRecTimeStream_methods},
    {Py_tp_members,TrigTableRecTimeStream_members},
    {Py_tp_getset,TrigTableRecTimeStream_getset},
    {Py_tp_new,TrigTableRecTimeStream_new},
    {Py_tp_doc,"TrigTableRecTimeStream native signal adapter."},
    {Py_nb_add,TrigTableRecTimeStream_add},
    {Py_nb_subtract,TrigTableRecTimeStream_sub},
    {Py_nb_multiply,TrigTableRecTimeStream_multiply},
    {Py_nb_true_divide,TrigTableRecTimeStream_div},
    {Py_nb_inplace_add,TrigTableRecTimeStream_inplace_add},
    {Py_nb_inplace_subtract,TrigTableRecTimeStream_inplace_sub},
    {Py_nb_inplace_multiply,TrigTableRecTimeStream_inplace_multiply},
    {Py_nb_inplace_true_divide,TrigTableRecTimeStream_inplace_div},
    {0,NULL}
};

/* Public name and GC ownership flags. */
/* Python type metadata for TrigTableRecTimeStreamType_spec. */
static PyType_Spec TrigTableRecTimeStreamType_spec = {
    "_pyo.TrigTableRecTimeStream_base",
    sizeof(TrigTableRecTimeStream),
    0,
    Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE|Py_TPFLAGS_HAVE_GC,
    TrigTableRecTimeStreamType_slots,
};

PyTypeObject *PyoCreateTrigTableRecTimeStreamType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&TrigTableRecTimeStreamType_spec,NULL);
}

/******************************/
/* TablePut object definition */
/******************************/
/* Python ownership around native TablePut state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    TableStream *table;
    TriggerStream *trig_stream;
    asig_table_put dsp;
} TablePut;

static void TablePut_compute_next_data_frame(TablePut *self)
{
    asig_table_put_process(&self->dsp);
}

static int TablePut_traverse(TablePut *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->table);
    Py_VISIT(self->trig_stream);

    return 0;
}

static int TablePut_clear(TablePut *self)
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

    asig_table_put_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Py_CLEAR(self->input);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->table);
    Py_CLEAR(self->trig_stream);

    return 0;
}

static void TablePut_dealloc(TablePut *self)
{
    pyo_GC_UNTRACK(self);
    TablePut_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *TablePut_setTable(TablePut *self, PyObject *arg)
{
    TableStream *table = Asig_GetTable(arg);
    if (!table)
    {
        return NULL;
    }

    if (Table_nativeStatus(asig_table_put_set_table(&self->dsp, table->core)) < 0)
    {
        Py_DECREF(table);
        return NULL;
    }

    Py_XSETREF(self->table, table);
    Py_RETURN_NONE;
}

static PyObject *TablePut_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *table;
    static char *keywords[] = {"input", "table", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OO", keywords, &input, &table))
    {
        return NULL;
    }

    TablePut *self = (TablePut *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP

    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    self->input_stream = Asig_GetStream(input, frames);
    self->table = Asig_GetTable(table);
    if (!self->input_stream || !self->table)
    {
        Py_DECREF(self);
        return NULL;
    }

    Py_INCREF(input);
    self->input = input;
    asig_status status = asig_table_put_init(
        &self->dsp,
        asig_server_get_sample_rate(server),
        frames,
        self->table->core,
        self->input_stream->core,
        NULL
    );
    if (Table_nativeStatus(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    MAKE_NEW_TRIGGER_STREAM(self->trig_stream, PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM), NULL);
    TriggerStream_setData(self->trig_stream, self->dsp.triggers);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TablePut_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

static PyObject *TablePut_getServer(TablePut *self)
{
    GET_SERVER
}

static PyObject *TablePut_getStream(TablePut *self)
{
    GET_STREAM
}

static PyObject *TablePut_getTriggerStream(TablePut *self)
{
    GET_TRIGGER_STREAM
}

static PyObject *TablePut_play(TablePut *self, PyObject *args, PyObject *kwds)
{
    asig_table_put_reset(&self->dsp);

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *TablePut_stop(TablePut *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Stop(&self->dsp.base, args, kwds);

    return result;
}

/* Python type metadata for TablePut_members. */
static PyMemberDef TablePut_members[] =
{
    {"server", T_OBJECT_EX, offsetof(TablePut, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(TablePut, stream), READONLY, "Stream object."},
    {"trig_stream", T_OBJECT_EX, offsetof(TablePut, trig_stream), READONLY, "Trigger Stream object."},
    {"input", T_OBJECT_EX, offsetof(TablePut, input), READONLY, "Input sound object."},
    {"table", T_OBJECT_EX, offsetof(TablePut, table), READONLY, "Table to record in."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TablePut_methods. */
static PyMethodDef TablePut_methods[] =
{
    {"getServer", (PyCFunction)TablePut_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TablePut_getStream, METH_NOARGS, "Returns stream object."},
    {"_getTriggerStream", (PyCFunction)TablePut_getTriggerStream, METH_NOARGS, "Returns trigger stream object."},
    {"setTable", (PyCFunction)TablePut_setTable, METH_O, "Sets a new data table."},
    {"play", (PyCFunction)TablePut_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)TablePut_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TablePutType_slots. */
static PyType_Slot TablePutType_slots[] =
{
    {Py_tp_dealloc, TablePut_dealloc},
    {Py_tp_doc, "TablePut objects. Record new value in input in a data table object."},
    {Py_tp_traverse, TablePut_traverse},
    {Py_tp_clear, TablePut_clear},
    {Py_tp_methods, TablePut_methods},
    {Py_tp_members, TablePut_members},
    {Py_tp_new, TablePut_new},
    {0, NULL}
};

/* Python type metadata for TablePutType_spec. */
static PyType_Spec TablePutType_spec =
{
    "_pyo.TablePut_base",
    sizeof(TablePut),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TablePutType_slots
};

PyTypeObject *
PyoCreateTablePutType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TablePutType_spec, NULL);
}

/******************************/
/* TableWrite object definition */
/******************************/
/* Python ownership references around native table recording state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    PyObject *pos;
    Stream *pos_stream;
    TableStream *table;
    asig_table_write dsp;
} TableWrite;

static void TableWrite_compute_next_data_frame(TableWrite *self)
{
    asig_table_write_process(&self->dsp);
}

static int TableWrite_traverse(TableWrite *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->pos);
    Py_VISIT(self->pos_stream);
    Py_VISIT(self->table);

    return 0;
}

static int TableWrite_clear(TableWrite *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_table_write_destroy(&self->dsp);

    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Py_CLEAR(self->pos_stream);
    Py_CLEAR(self->pos);
    Py_CLEAR(self->table);
    Py_CLEAR(self->server);

    return 0;
}

static void TableWrite_dealloc(TableWrite *self)
{
    pyo_GC_UNTRACK(self);
    TableWrite_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

/* Retain both the position provider and its wrapper before replacing the connection. */
static PyObject *TableWrite_setPos(TableWrite *self, PyObject *arg)
{
    PyObject *stream = PyObject_CallMethod(arg, "_getStream", NULL);
    if (!stream)
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(stream, PyoType_GetCurrent(PYO_RUNTIME_TYPE_STREAM)) ||
        !asig_stream_is_valid(((Stream *)stream)->core, self->dsp.base.bufsize))
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_TypeError, "Position must provide a compatible audio stream.");
        return NULL;
    }

    Py_INCREF(arg);
    asig_table_write_set_pos(&self->dsp, ((Stream *)stream)->core);
    Py_XSETREF(self->pos_stream, (Stream *)stream);
    Py_XSETREF(self->pos, arg);

    Py_RETURN_NONE;
}

static PyObject *TableWrite_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *inputtmp, *postmp, *tabletmp;
    int mode = 0, maxwindow = 1024;

    static char *keywords[] = {"input", "pos", "table", "mode", "maxwindow", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OOO|ii", keywords, &inputtmp, &postmp, &tabletmp, &mode, &maxwindow))
    {
        return NULL;
    }

    TableWrite *self = (TableWrite *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    self->input_stream = Asig_GetStream(
        inputtmp,
        asig_server_get_buffer_size(&((Server *)self->server)->dsp)
    );
    if (!self->input_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input = Py_NewRef(inputtmp);
    if (!PyObject_TypeCheck((PyObject *)self->input_stream, PyoType_GetCurrent(PYO_RUNTIME_TYPE_STREAM)))
    {
        PyErr_SetString(PyExc_TypeError, "Input must provide an audio stream.");
        Py_DECREF(self);
        return NULL;
    }

    self->table = Asig_GetTable(tabletmp);
    if (!self->table)
    {
        Py_DECREF(self);
        return NULL;
    }

    PyObject *result = TableWrite_setPos(self, postmp);
    if (!result)
    {
        Py_DECREF(self);
        return NULL;
    }

    Py_DECREF(result);
    asig_status status = asig_table_write_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->table->core,
        self->input_stream->core,
        self->pos_stream->core,
        NULL
    );

    if (status != ASIG_OK)
    {
        if (status == ASIG_OUT_OF_MEMORY)
        {
            PyErr_NoMemory();
        }
        else
        {
            PyErr_SetString(PyExc_ValueError, "Invalid table writer configuration.");
        }

        Py_DECREF(self);
        return NULL;
    }

    asig_table_write_set_mode(&self->dsp, mode);
    asig_table_write_set_max_window(&self->dsp, maxwindow);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TableWrite_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

static PyObject *TableWrite_getServer(TableWrite *self)
{
    GET_SERVER
}

static PyObject *TableWrite_getStream(TableWrite *self)
{
    GET_STREAM
}

static PyObject *TableWrite_play(TableWrite *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *TableWrite_stop(TableWrite *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *TableWrite_setTable(TableWrite *self, PyObject *arg)
{
    TableStream *next = Asig_GetTable(arg);
    if (!next)
    {
        return NULL;
    }

    asig_table_write_set_table(&self->dsp, next->core);

    Py_XSETREF(self->table, next);

    Py_RETURN_NONE;
}

/* Python type metadata for TableWrite_members. */
static PyMemberDef TableWrite_members[] =
{
    {"server", T_OBJECT_EX, offsetof(TableWrite, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(TableWrite, stream), 0, "Stream object."},
    {"input", T_OBJECT_EX, offsetof(TableWrite, input), 0, "Input sound object."},
    {"table", T_OBJECT_EX, offsetof(TableWrite, table), 0, "Table to record in."},
    {"pos", T_OBJECT_EX, offsetof(TableWrite, pos), 0, "Position in the Table to record in."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TableWrite_methods. */
static PyMethodDef TableWrite_methods[] =
{
    {"getServer", (PyCFunction)TableWrite_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TableWrite_getStream, METH_NOARGS, "Returns stream object."},
    {"setTable", (PyCFunction)TableWrite_setTable, METH_O, "Sets a new table."},
    {"setPos", (PyCFunction)TableWrite_setPos, METH_O, "Sets position in the sound table."},
    {"play", (PyCFunction)TableWrite_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)TableWrite_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TableWriteType_slots. */
static PyType_Slot TableWriteType_slots[] =
{
    {Py_tp_dealloc, TableWrite_dealloc},
    {Py_tp_doc, "TableWrite objects. Record audio input in a table object."},
    {Py_tp_traverse, TableWrite_traverse},
    {Py_tp_clear, TableWrite_clear},
    {Py_tp_methods, TableWrite_methods},
    {Py_tp_members, TableWrite_members},
    {Py_tp_new, TableWrite_new},
    {0, NULL}
};

/* Python type metadata for TableWriteType_spec. */
static PyType_Spec TableWriteType_spec =
{
    "_pyo.TableWrite_base",
    sizeof(TableWrite),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TableWriteType_slots
};

PyTypeObject *
PyoCreateTableWriteType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TableWriteType_spec, NULL);
}

/*************************/
/* SharedTable structure */
/*************************/
/* Python ownership adapter for SharedTable. */
typedef struct
{
    AsigTableOwner owner;
    asig_shared_table dsp;
} SharedTable;

static int SharedTable_traverse(SharedTable *self, visitproc visit, void *arg)
{
    Py_VISIT(self->owner.server);
    Py_VISIT(self->owner.tablestream);

    return 0;
}

static int SharedTable_clear(SharedTable *self)
{
    AsigTableOwner_detach(&self->owner);
    asig_shared_table_destroy(&self->dsp);

    return 0;
}

static void SharedTable_dealloc(SharedTable *self)
{
    pyo_GC_UNTRACK(self);
    SharedTable_clear(self);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *SharedTable_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    const char *name;
    int create;
    Py_ssize_t size;
    static char *keywords[] = {"name", "create", "size", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "sin", keywords, &name, &create, &size))
    {
        return NULL;
    }

    SharedTable *self = (SharedTable *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    double rate = asig_server_get_sample_rate(&((Server *)PyServer_get_server())->dsp);
    asig_status status = asig_shared_table_init(&self->dsp, name, create, (size_t)size, rate, NULL);
    if (Table_nativeStatus(status) < 0 || AsigTableOwner_bind(&self->owner, &self->dsp.storage) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    return (PyObject *)self;
}

static PyObject *SharedTable_setData(SharedTable *self, PyObject *arg)
{

    return AsigTableOwner_setTable(&self->owner, arg);
}

/* Python type metadata for SharedTable_members. */
static PyMemberDef SharedTable_members[] =
{
    {"server", T_OBJECT_EX, offsetof(SharedTable, owner.server), READONLY, "Pyo server."},
    {"tablestream", T_OBJECT_EX, offsetof(SharedTable, owner.tablestream), READONLY, "Table stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for SharedTable_methods. */
static PyMethodDef SharedTable_methods[] =
{
    {"getServer", (PyCFunction)AsigTableOwner_getServer, METH_NOARGS, "Returns server object."},
    {"copy", (PyCFunction)AsigTableOwner_copy, METH_O, "Copy data from table given in argument."},
    {"copyData", (PyCFunction)AsigTableOwner_copyData, METH_VARARGS | METH_KEYWORDS, "Copy data from table given in argument."},
    {"rotate", (PyCFunction)AsigTableOwner_rotate, METH_VARARGS | METH_KEYWORDS, "Rotate table around position as argument."},
    {"setTable", (PyCFunction)AsigTableOwner_setTable, METH_O, "Sets the table content from a list of floats (must be the same size as the object size)."},
    {"getTable", (PyCFunction)AsigTableOwner_getTable, METH_NOARGS, "Returns a list of table samples."},
    {
        "getViewTable", (PyCFunction)AsigTableOwner_getViewTable, METH_VARARGS | METH_KEYWORDS, "Returns a list of pixel coordinates for drawing the table."
    }
    ,
    {"getTableStream", (PyCFunction)AsigTableOwner_getTableStream, METH_NOARGS, "Returns table stream object created by this table."},
    {"setData", (PyCFunction)SharedTable_setData, METH_O, "Sets the table from samples in a text file."},
    {"normalize", (PyCFunction)AsigTableOwner_normalize, METH_VARARGS | METH_KEYWORDS, "Normalize table samples"},
    {"reset", (PyCFunction)AsigTableOwner_reset, METH_NOARGS, "Resets table samples to 0.0"},
    {"removeDC", (PyCFunction)AsigTableOwner_removeDC, METH_NOARGS, "Filter out DC offset from the table's data."},
    {"reverse", (PyCFunction)AsigTableOwner_reverse, METH_NOARGS, "Reverse the table's data."},
    {"invert", (PyCFunction)AsigTableOwner_invert, METH_NOARGS, "Reverse the table's data in amplitude."},
    {"rectify", (PyCFunction)AsigTableOwner_rectify, METH_NOARGS, "Positive rectification of the table's data."},
    {"bipolarGain", (PyCFunction)AsigTableOwner_bipolarGain, METH_VARARGS | METH_KEYWORDS, "Apply different amp values to positive and negative samples."},
    {"lowpass", (PyCFunction)AsigTableOwner_lowpass, METH_VARARGS | METH_KEYWORDS, "Apply a one-pole lowpass filter on table's samples."},
    {"fadein", (PyCFunction)AsigTableOwner_fadein, METH_VARARGS | METH_KEYWORDS, "Apply a gradual increase in the level of the table's samples."},
    {"fadeout", (PyCFunction)AsigTableOwner_fadeout, METH_VARARGS | METH_KEYWORDS, "Apply a gradual decrease in the level of the table's samples."},
    {"pow", (PyCFunction)AsigTableOwner_pow, METH_VARARGS | METH_KEYWORDS, "Apply a power function on each sample in the table."},
    {"put", (PyCFunction)AsigTableOwner_put, METH_VARARGS | METH_KEYWORDS, "Puts a value at specified position in the table."},
    {"get", (PyCFunction)AsigTableOwner_get, METH_VARARGS | METH_KEYWORDS, "Gets the value at specified position in the table."},
    {"getSize", (PyCFunction)AsigTableOwner_getSize, METH_NOARGS, "Return the size of the table in samples."},
    {"getRate", (PyCFunction)AsigTableOwner_getRate, METH_NOARGS, "Return the frequency (in cps) that reads the sound without pitch transposition."},
    {"add", (PyCFunction)AsigTableOwner_add, METH_O, "Performs table addition."},
    {"sub", (PyCFunction)AsigTableOwner_sub, METH_O, "Performs table substraction."},
    {"mul", (PyCFunction)AsigTableOwner_mul, METH_O, "Performs table multiplication."},
    {"div", (PyCFunction)AsigTableOwner_div, METH_O, "Performs table division."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for SharedTableType_slots. */
static PyType_Slot SharedTableType_slots[] =
{
    {Py_tp_dealloc, SharedTable_dealloc},
    {Py_tp_doc, "SharedTable objects. Generates an empty table."},
    {Py_tp_traverse, SharedTable_traverse},
    {Py_tp_clear, SharedTable_clear},
    {Py_tp_methods, SharedTable_methods},
    {Py_tp_members, SharedTable_members},
    {Py_tp_new, SharedTable_new},
    {0, NULL}
};

/* Python type metadata for SharedTableType_spec. */
static PyType_Spec SharedTableType_spec =
{
    "_pyo.SharedTable_base",
    sizeof(SharedTable),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    SharedTableType_slots
};

PyTypeObject *
PyoCreateSharedTableType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SharedTableType_spec, NULL);
}
