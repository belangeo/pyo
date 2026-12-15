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
#include "servermodule.h"
#include "streammodule.h"
#include "dummymodule.h"
#include "matrixmodule.h"
#include "asigmodule.h"

#include <limits.h>

/*************************/
/* MatrixStream structure */
/*************************/
static int MatrixStream_traverse(MatrixStream *self, visitproc visit, void *arg)
{
    Py_VISIT(self->owner);
    return 0;
}

static int MatrixStream_clear(MatrixStream *self)
{
    self->core = NULL;
    Py_CLEAR(self->owner);

    return 0;
}

static void MatrixStream_dealloc(MatrixStream *self)
{
    pyo_GC_UNTRACK(self);
    MatrixStream_clear(self);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *MatrixStream_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    return type->tp_alloc(type, 0);
}

int MatrixStream_getWidth(MatrixStream *self)
{
    return self->core ? (int)self->core->width : 0;
}

int MatrixStream_getHeight(MatrixStream *self)
{
    return self->core ? (int)self->core->height : 0;
}

MYFLT MatrixStream_getInterpPointFromPos(MatrixStream *self, MYFLT x, MYFLT y)
{
    return asig_matrix_is_valid(self->core) ? asig_matrix_interpolate(self->core, x, y) : 0;
}

MYFLT MatrixStream_getPointFromPos(MatrixStream *self, long x, long y)
{
    if (!self->core || x < 0 || y < 0 || (size_t)x >= self->core->width || (size_t)y >= self->core->height)
    {
        return 0;
    }

    return asig_matrix_get(self->core, (size_t)x, (size_t)y);
}

/* Python matrix-stream type slots. */
/* Python type metadata for the migrated object. */
static PyType_Slot MatrixStreamType_slots[] = {
    {Py_tp_dealloc, MatrixStream_dealloc},
    {Py_tp_doc, "MatrixStream objects. Internal owner-backed matrix descriptors."},
    {Py_tp_traverse, MatrixStream_traverse},
    {Py_tp_clear, MatrixStream_clear},
    {Py_tp_new, MatrixStream_new},
    {0, NULL}
};

/* Python matrix-stream type description. */
/* Python type metadata for the migrated object. */
static PyType_Spec MatrixStreamType_spec = {
    "_pyo.MatrixStream", sizeof(MatrixStream), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, MatrixStreamType_slots
};

PyTypeObject *PyoCreateMatrixStreamType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MatrixStreamType_spec, NULL);
}

/* Python references around the native matrix storage owner. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    MatrixStream *matrixstream;
    asig_new_matrix dsp;
} NewMatrix;

static int NewMatrix_traverse(NewMatrix *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->matrixstream);
    return 0;
}

static int NewMatrix_clear(NewMatrix *self)
{
    if (self->matrixstream)
    {
        self->matrixstream->core = NULL;
        Py_CLEAR(self->matrixstream->owner);
    }

    asig_new_matrix_destroy(&self->dsp);
    Py_CLEAR(self->matrixstream);
    Py_CLEAR(self->server);

    return 0;
}

static void NewMatrix_dealloc(NewMatrix *self)
{
    pyo_GC_UNTRACK(self);
    NewMatrix_clear(self);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

/* Convert all nested values before mutation; the caller owns the prepared sample array. */
static MYFLT *NewMatrix_parseData(PyObject *value, size_t *width, size_t *height)
{
    if (!PyList_Check(value))
    {
        PyErr_SetString(PyExc_TypeError, "Matrix data must be a list of rows.");
        return NULL;
    }

    Py_ssize_t rows = PyList_GET_SIZE(value);
    PyObject *first = rows ? PyList_GET_ITEM(value, 0) : NULL;
    if (!first || !PyList_Check(first))
    {
        PyErr_SetString(PyExc_ValueError, "Matrix data must contain nonempty rows.");
        return NULL;
    }

    *width = (size_t)PyList_GET_SIZE(first);
    *height = (size_t)rows;
    if (!asig_matrix_size_is_valid(*width, *height) || *width > PY_SSIZE_T_MAX / sizeof(MYFLT) / *height)
    {
        PyErr_SetString(PyExc_ValueError, "Matrix dimensions are invalid.");
        return NULL;
    }

    MYFLT *data = PyMem_Malloc(*width * *height * sizeof(*data));
    if (!data)
    {
        PyErr_NoMemory();
        return NULL;
    }

    for (size_t y = 0; y < *height; y++)
    {
        PyObject *row = PyList_GET_ITEM(value, (Py_ssize_t)y);
        if (!PyList_Check(row) || (size_t)PyList_GET_SIZE(row) != *width)
        {
            PyMem_Free(data);
            PyErr_SetString(PyExc_ValueError, "Every matrix row must have the same width.");
            return NULL;
        }

        for (size_t x = 0; x < *width; x++)
        {
            data[y * *width + x] = (MYFLT)PyFloat_AsDouble(PyList_GET_ITEM(row, (Py_ssize_t)x));
            if (PyErr_Occurred())
            {
                PyMem_Free(data);
                return NULL;
            }
        }
    }

    return data;
}

static PyObject *NewMatrix_setMatrix(NewMatrix *self, PyObject *value)
{
    size_t width, height;
    MYFLT *data = NewMatrix_parseData(value, &width, &height);
    if (!data)
    {
        return NULL;
    }

    if (width != self->dsp.matrix.width || height != self->dsp.matrix.height)
    {
        PyMem_Free(data);
        PyErr_SetString(PyExc_ValueError, "Matrix data must match the current dimensions.");
        return NULL;
    }

    asig_matrix_set(&self->dsp.matrix, data);
    PyMem_Free(data);
    Py_RETURN_NONE;
}

static PyObject *NewMatrix_setData(NewMatrix *self, PyObject *value)
{
    size_t width, height;
    MYFLT *data = NewMatrix_parseData(value, &width, &height);
    if (!data)
    {
        return NULL;
    }

    asig_status status = asig_new_matrix_replace(&self->dsp, width, height, data);
    PyMem_Free(data);
    if (status != ASIG_OK)
    {
        return PyErr_NoMemory();
    }

    Py_RETURN_NONE;
}

static PyObject *NewMatrix_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    Py_ssize_t width, height;
    PyObject *initial = NULL;
    static char *keywords[] = {"width", "height", "init", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "nn|O", keywords, &width, &height, &initial))
    {
        return NULL;
    }

    if (width <= 0 || height <= 0 || !asig_matrix_size_is_valid((size_t)width, (size_t)height))
    {
        PyErr_SetString(PyExc_ValueError, "Matrix dimensions must be positive and representable.");
        return NULL;
    }

    NewMatrix *self = (NewMatrix *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    self->server = PyServer_get_server();
    if (!self->server)
    {
        PyErr_SetString(PyExc_RuntimeError, "No current server.");
        Py_DECREF(self);
        return NULL;
    }

    Py_INCREF(self->server);
    if (asig_new_matrix_init(&self->dsp, (size_t)width, (size_t)height, NULL) != ASIG_OK)
    {
        Py_DECREF(self);
        return PyErr_NoMemory();
    }

    self->matrixstream = (MatrixStream *)MatrixStream_new(
        PyoType_GetCurrent(PYO_RUNTIME_TYPE_MATRIX_STREAM), NULL, NULL);
    if (!self->matrixstream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->matrixstream->core = &self->dsp.matrix;
    Py_INCREF(self);
    self->matrixstream->owner = (PyObject *)self;
    if (initial)
    {
        PyObject *result = NewMatrix_setMatrix(self, initial);
        if (!result)
        {
            NewMatrix_clear(self);
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    return (PyObject *)self;
}

static PyObject *NewMatrix_getServer(NewMatrix *self)
{
    GET_SERVER
}

static PyObject *NewMatrix_getMatrixStream(NewMatrix *self)
{
    GET_MATRIX_STREAM
}

static PyObject *NewMatrix_getSize(NewMatrix *self)
{
    return Py_BuildValue("(nn)", (Py_ssize_t)self->dsp.matrix.width, (Py_ssize_t)self->dsp.matrix.height);
}

static PyObject *NewMatrix_getRate(NewMatrix *self)
{
    MYFLT rate = (MYFLT)asig_server_get_sample_rate(&((Server *)self->server)->dsp);
    return PyFloat_FromDouble(rate / (MYFLT)self->dsp.matrix.width);
}

static PyObject *NewMatrix_getData(NewMatrix *self)
{
    asig_matrix *matrix = &self->dsp.matrix;
    PyObject *data = PyList_New((Py_ssize_t)matrix->height);
    if (!data)
    {
        return NULL;
    }

    for (size_t y = 0; y < matrix->height; y++)
    {
        PyObject *row = PyList_New((Py_ssize_t)matrix->width);
        if (!row)
        {
            Py_DECREF(data);
            return NULL;
        }

        PyList_SET_ITEM(data, (Py_ssize_t)y, row);
        for (size_t x = 0; x < matrix->width; x++)
        {
            PyObject *value = PyFloat_FromDouble(matrix->data[y][x]);
            if (!value)
            {
                Py_DECREF(data);
                return NULL;
            }

            PyList_SET_ITEM(row, (Py_ssize_t)x, value);
        }
    }

    return data;
}

static PyObject *NewMatrix_getViewData(NewMatrix *self)
{
    asig_matrix *matrix = &self->dsp.matrix;
    PyObject *data = PyList_New((Py_ssize_t)(matrix->width * matrix->height));
    if (!data)
    {
        return NULL;
    }

    for (size_t y = 0; y < matrix->height; y++)
    {
        for (size_t x = 0; x < matrix->width; x++)
        {
            PyObject *value = PyFloat_FromDouble(matrix->data[y][x] * 128 + 128);
            if (!value)
            {
                Py_DECREF(data);
                return NULL;
            }

            PyList_SET_ITEM(data, (Py_ssize_t)(y * matrix->width + x), value);
        }
    }

    return data;
}

static PyObject *NewMatrix_getImageData(NewMatrix *self)
{
    asig_matrix *matrix = &self->dsp.matrix;
    size_t count = matrix->width * matrix->height;
    if (count > PY_SSIZE_T_MAX / 3)
    {
        PyErr_SetString(PyExc_OverflowError, "Matrix image is too large.");
        return NULL;
    }

    PyObject *image = PyByteArray_FromStringAndSize(NULL, (Py_ssize_t)(count * 3));
    if (!image)
    {
        return NULL;
    }

    unsigned char *bytes = (unsigned char *)PyByteArray_AS_STRING(image);
    for (size_t y = 0; y < matrix->height; y++)
    {
        for (size_t x = 0; x < matrix->width; x++)
        {
            MYFLT scaled = matrix->data[y][x] * 128 + 128;
            double value = isfinite(scaled) ? fmod(trunc(scaled), 256) : 0;
            unsigned char pixel = (unsigned char)(value < 0 ? value + 256 : value);
            size_t index = (y * matrix->width + x) * 3;
            bytes[index] = bytes[index + 1] = bytes[index + 2] = pixel;
        }
    }

    return image;
}

static PyObject *NewMatrix_normalize(NewMatrix *self, PyObject *args, PyObject *kwds)
{
    MYFLT level = (MYFLT).99;
    static char *keywords[] = {"level", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_F, keywords, &level))
    {
        return NULL;
    }

    asig_matrix_normalize(&self->dsp.matrix, level);
    Py_RETURN_NONE;
}

static PyObject *NewMatrix_blur(NewMatrix *self)
{
    size_t count = asig_matrix_blur_scratch_size(&self->dsp.matrix);
    if (count == 0)
    {
        Py_RETURN_NONE;
    }

    MYFLT *scratch = PyMem_Malloc(count * sizeof(*scratch));
    if (!scratch)
    {
        return PyErr_NoMemory();
    }

    asig_matrix_blur(&self->dsp.matrix, scratch);
    PyMem_Free(scratch);
    Py_RETURN_NONE;
}

static PyObject *NewMatrix_boost(NewMatrix *self, PyObject *args, PyObject *kwds)
{
    MYFLT minimum = -1, maximum = 1, boost = (MYFLT).01;
    static char *keywords[] = {"min", "max", "boost", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE__FFF, keywords, &minimum, &maximum, &boost))
    {
        return NULL;
    }

    if (minimum > maximum)
    {
        PyErr_SetString(PyExc_ValueError, "Minimum cannot exceed maximum.");
        return NULL;
    }

    asig_matrix_boost(&self->dsp.matrix, minimum, maximum, boost);
    Py_RETURN_NONE;
}

static PyObject *NewMatrix_put(NewMatrix *self, PyObject *args, PyObject *kwds)
{
    MYFLT value;
    Py_ssize_t x = 0, y = 0;
    static char *keywords[] = {"value", "x", "y", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_F "|nn", keywords, &value, &x, &y))
    {
        return NULL;
    }

    if (x < 0 || y < 0 || (size_t)x >= self->dsp.matrix.width || (size_t)y >= self->dsp.matrix.height)
    {
        PyErr_SetString(PyExc_TypeError, "Position outside matrix boundaries.");
        return NULL;
    }

    asig_matrix_put(&self->dsp.matrix, (size_t)x, (size_t)y, value);
    Py_RETURN_NONE;
}

static PyObject *NewMatrix_get(NewMatrix *self, PyObject *args, PyObject *kwds)
{
    Py_ssize_t x, y;
    static char *keywords[] = {"x", "y", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "nn", keywords, &x, &y))
    {
        return NULL;
    }

    if (x < 0 || y < 0 || (size_t)x >= self->dsp.matrix.width || (size_t)y >= self->dsp.matrix.height)
    {
        PyErr_SetString(PyExc_TypeError, "Position outside matrix boundaries.");
        return NULL;
    }

    return PyFloat_FromDouble(asig_matrix_get(&self->dsp.matrix, (size_t)x, (size_t)y));
}

static PyObject *NewMatrix_getInterpolated(NewMatrix *self, PyObject *args, PyObject *kwds)
{
    MYFLT x = 0, y = 0;
    static char *keywords[] = {"x", "y", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE__FF, keywords, &x, &y))
    {
        return NULL;
    }

    if (!isfinite(x) || !isfinite(y) || x < 0 || y < 0 || x > 1 || y > 1)
    {
        PyErr_SetString(PyExc_TypeError, "Position outside normalized matrix boundaries.");
        return NULL;
    }

    return PyFloat_FromDouble(asig_matrix_interpolate(&self->dsp.matrix, x, y));
}

static PyObject *NewMatrix_genSineTerrain(NewMatrix *self, PyObject *args, PyObject *kwds)
{
    MYFLT frequency = 1, phase = (MYFLT).0625;
    static char *keywords[] = {"freq", "phase", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE__FF, keywords, &frequency, &phase))
    {
        return NULL;
    }

    asig_matrix_sine_terrain(&self->dsp.matrix, frequency, phase);
    Py_RETURN_NONE;
}

/* Python type metadata for the migrated object. */
static PyMemberDef NewMatrix_members[] =
{
    {"server", T_OBJECT_EX, offsetof(NewMatrix, server), 0, "Pyo server."},
    {"matrixstream", T_OBJECT_EX, offsetof(NewMatrix, matrixstream), 0, "Matrix stream object."},
    {NULL}  /* Sentinel */
};

/* Python type metadata for the migrated object. */
static PyMethodDef NewMatrix_methods[] =
{
    {"getServer", (PyCFunction)NewMatrix_getServer, METH_NOARGS, "Returns server object."},
    {"getData", (PyCFunction)NewMatrix_getData, METH_NOARGS, "Returns a list of matrix samples."},
    {"getViewData", (PyCFunction)NewMatrix_getViewData, METH_NOARGS, "Returns a list of matrix samples normalized between 0 and 256 ."},
    {"getImageData", (PyCFunction)NewMatrix_getImageData, METH_NOARGS, "Returns a list of matrix samples in tuple of 3 ints normalized between 0 and 256 ."},
    {"getMatrixStream", (PyCFunction)NewMatrix_getMatrixStream, METH_NOARGS, "Returns matrixstream object created by this matrix."},
    {"setMatrix", (PyCFunction)NewMatrix_setMatrix, METH_O, "Sets the matrix from a list of list of floats (must be the same size as the object size)."},
    {"setData", (PyCFunction)NewMatrix_setData, METH_O, "Sets the matrix from a list of list of floats (resizes the matrix)."},
    {"normalize", (PyCFunction)NewMatrix_normalize, METH_VARARGS | METH_KEYWORDS, "Normalize matrix samples between -1 and 1"},
    {"blur", (PyCFunction)NewMatrix_blur, METH_NOARGS, "Blur the matrix."},
    {"genSineTerrain", (PyCFunction)NewMatrix_genSineTerrain, METH_VARARGS | METH_KEYWORDS, "Generate a modulated sinusoidal terrain."},
    {"boost", (PyCFunction)NewMatrix_boost, METH_VARARGS | METH_KEYWORDS, "Boost the contrast of the matrix."},
    {"put", (PyCFunction)NewMatrix_put, METH_VARARGS | METH_KEYWORDS, "Puts a value at specified position in the matrix."},
    {"get", (PyCFunction)NewMatrix_get, METH_VARARGS | METH_KEYWORDS, "Gets the value at specified position in the matrix."},
    {"getInterpolated", (PyCFunction)NewMatrix_getInterpolated, METH_VARARGS | METH_KEYWORDS, "Gets the value at normalized position in the matrix."},
    {"getSize", (PyCFunction)NewMatrix_getSize, METH_NOARGS, "Return the size of the matrix in samples."},
    {"getRate", (PyCFunction)NewMatrix_getRate, METH_NOARGS, "Return the frequency (in cps) that reads the sound without pitch transposition."},
    {NULL}  /* Sentinel */
};

/* Python type metadata for the migrated object. */
static PyType_Slot NewMatrixType_slots[] =
{
    {Py_tp_dealloc, NewMatrix_dealloc},
    {Py_tp_doc, "NewMatrix objects. Generates an empty matrix."},
    {Py_tp_traverse, NewMatrix_traverse},
    {Py_tp_clear, NewMatrix_clear},
    {Py_tp_methods, NewMatrix_methods},
    {Py_tp_members, NewMatrix_members},
    {Py_tp_new, NewMatrix_new},
    {0, NULL}
};

/* Python type metadata for the migrated object. */
static PyType_Spec NewMatrixType_spec =
{
    "_pyo.NewMatrix_base",
    sizeof(NewMatrix),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    NewMatrixType_slots
};

PyTypeObject *PyoCreateNewMatrixType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &NewMatrixType_spec, NULL);
}

/******************************/
/* MatrixRec object definition */
/******************************/
/* Python lifetime references around native one-shot matrix recording state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    PyObject *matrix;
    MatrixStream *matrix_stream;
    TriggerStream *trig_stream;
    asig_matrix_rec dsp;
} MatrixRec;

static void MatrixRec_compute_next_data_frame(MatrixRec *self)
{
    asig_matrix_rec_process(&self->dsp);
}

static int MatrixRec_traverse(MatrixRec *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->matrix);
    Py_VISIT(self->matrix_stream);
    Py_VISIT(self->trig_stream);
    return 0;
}

static int MatrixRec_clear(MatrixRec *self)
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

    asig_matrix_rec_destroy(&self->dsp);
    Py_CLEAR(self->trig_stream);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Py_CLEAR(self->matrix_stream);
    Py_CLEAR(self->matrix);
    Py_CLEAR(self->server);
    return 0;
}

static void MatrixRec_dealloc(MatrixRec *self)
{
    pyo_GC_UNTRACK(self);
    MatrixRec_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *MatrixRec_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *matrix;
    MYFLT fade_time = 0;
    int delay = 0;
    static char *keywords[] = {"input", "matrix", "fadetime", "delay", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_OO_FI, keywords, &input, &matrix, &fade_time, &delay))
    {
        return NULL;
    }

    if (delay < 0 || !isfinite(fade_time) || fade_time < 0)
    {
        PyErr_SetString(PyExc_ValueError, "Delay and fade time must be nonnegative and fade time finite.");
        return NULL;
    }

    MatrixRec *self = (MatrixRec *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    self->matrix_stream = Asig_GetMatrix(matrix);
    if (!self->matrix_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    Py_INCREF(input);
    self->input = input;
    Py_INCREF(matrix);
    self->matrix = matrix;
    asig_status status = asig_matrix_rec_init_from_server(&self->dsp,
        &((Server *)self->server)->dsp, self->matrix_stream->core, self->input_stream->core,
        fade_time, (size_t)delay, NULL);
    if (status != ASIG_OK)
    {
        if (status == ASIG_OUT_OF_MEMORY)
        {
            PyErr_NoMemory();
        }
        else
        {
            PyErr_SetString(PyExc_ValueError, "Invalid matrix recorder configuration.");
        }

        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MatrixRec_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PyTypeObject *trigger_type = PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM);
    self->trig_stream = (TriggerStream *)trigger_type->tp_alloc(trigger_type, 0);
    if (!self->trig_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->trig_stream->data = self->dsp.triggers;
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    return (PyObject *)self;
}

static PyObject *MatrixRec_getServer(MatrixRec *self)
{
    GET_SERVER
}

static PyObject *MatrixRec_getStream(MatrixRec *self)
{
    GET_STREAM
}

static PyObject *MatrixRec_getTriggerStream(MatrixRec *self)
{
    if (!self->trig_stream)
    {
        PyErr_SetString(PyExc_RuntimeError, "Trigger stream is unavailable.");
        return NULL;
    }

    if (!self->trig_stream->owner)
    {
        Py_INCREF(self);
        self->trig_stream->owner = (PyObject *)self;
    }

    Py_INCREF(self->trig_stream);
    return (PyObject *)self->trig_stream;
}

static PyObject *MatrixRec_play(MatrixRec *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
    if (result)
    {
        asig_matrix_rec_reset(&self->dsp);
    }

    return result;
}

static PyObject *MatrixRec_stop(MatrixRec *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *MatrixRec_setMatrix(MatrixRec *self, PyObject *arg)
{
    MatrixStream *next = Asig_GetMatrix(arg);
    if (!next)
    {
        return NULL;
    }

    if (asig_matrix_rec_set_matrix(&self->dsp, next->core) != ASIG_OK)
    {
        Py_DECREF(next);
        PyErr_SetString(PyExc_ValueError, "Invalid recording matrix.");
        return NULL;
    }

    Py_INCREF(arg);
    Py_XSETREF(self->matrix_stream, next);
    Py_XSETREF(self->matrix, arg);
    Py_RETURN_NONE;
}

static PyObject *MatrixRec_setInput(MatrixRec *self, PyObject *arg)
{
    Stream *next = Asig_GetStream(arg, self->dsp.base.bufsize);
    if (!next)
    {
        return NULL;
    }

    if (asig_matrix_rec_set_input(&self->dsp, next->core) != ASIG_OK)
    {
        Py_DECREF(next);
        PyErr_SetString(PyExc_ValueError, "Invalid recording input.");
        return NULL;
    }

    Py_INCREF(arg);
    Py_XSETREF(self->input_stream, next);
    Py_XSETREF(self->input, arg);
    Py_RETURN_NONE;
}

static PyObject *MatrixRec_get_input(MatrixRec *self, void *closure)
{
    (void)closure;
    Py_INCREF(self->input);
    return self->input;
}

static int MatrixRec_set_input(MatrixRec *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a recording connection.");
        return -1;
    }

    PyObject *result = MatrixRec_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *MatrixRec_get_matrix(MatrixRec *self, void *closure)
{
    (void)closure;
    Py_INCREF(self->matrix);
    return self->matrix;
}

static int MatrixRec_set_matrix(MatrixRec *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a recording connection.");
        return -1;
    }

    PyObject *result = MatrixRec_setMatrix(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *MatrixRec_get_trigger(MatrixRec *self, void *closure)
{
    (void)closure;
    return MatrixRec_getTriggerStream(self);
}

/* Python properties commit native connections before releasing replaced sources. */
static PyGetSetDef MatrixRec_getset[] = {
    {"matrix", (getter)MatrixRec_get_matrix, (setter)MatrixRec_set_matrix, NULL, NULL},
    {"input", (getter)MatrixRec_get_input, (setter)MatrixRec_set_input, NULL, NULL},
    {"trig_stream", (getter)MatrixRec_get_trigger, NULL, NULL, NULL},
    {NULL}
};

/* Python type metadata for the migrated object. */
static PyMemberDef MatrixRec_members[] =
{
    {"server", T_OBJECT_EX, offsetof(MatrixRec, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(MatrixRec, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Python type metadata for the migrated object. */
static PyMethodDef MatrixRec_methods[] =
{
    {"getServer", (PyCFunction)MatrixRec_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)MatrixRec_getStream, METH_NOARGS, "Returns stream object."},
    {"_getTriggerStream", (PyCFunction)MatrixRec_getTriggerStream, METH_NOARGS, "Returns trigger stream object."},
    {"setInput", (PyCFunction)MatrixRec_setInput, METH_O, "Replace the recording source."},
    {"setMatrix", (PyCFunction)MatrixRec_setMatrix, METH_O, "Sets a new Matrix."},
    {"play", (PyCFunction)MatrixRec_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)MatrixRec_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {NULL}  /* Sentinel */
};

/* Python type metadata for the migrated object. */
static PyType_Slot MatrixRecType_slots[] =
{
    {Py_tp_dealloc, MatrixRec_dealloc},
    {Py_tp_doc, "MatrixRec objects. Record audio input in a Matrix object."},
    {Py_tp_traverse, MatrixRec_traverse},
    {Py_tp_clear, MatrixRec_clear},
    {Py_tp_methods, MatrixRec_methods},
    {Py_tp_members, MatrixRec_members},
    {Py_tp_getset, MatrixRec_getset},
    {Py_tp_new, MatrixRec_new},
    {0, NULL}
};

/* Python type metadata for the migrated object. */
static PyType_Spec MatrixRecType_spec =
{
    "_pyo.MatrixRec_base",
    sizeof(MatrixRec),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MatrixRecType_slots
};

PyTypeObject *PyoCreateMatrixRecType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MatrixRecType_spec, NULL);
}

/******************************/
/* MatrixRecLoop object definition */
/******************************/
/* Translate native preparation/connection errors without committing Python owners. */
static int matrix_writer_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid matrix writer configuration, dimensions or source connection.");
    }

    return -1;
}

/* Retained matrix/input/trigger owners and concrete native looping recorder. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PyObject *input;
    Stream *input_stream;
    PyObject *matrix;
    MatrixStream *matrix_stream;
    TriggerStream *trig_stream;
    asig_matrix_rec_loop dsp;
} MatrixRecLoop;

static void MatrixRecLoop_compute_next_data_frame(MatrixRecLoop *self)
{
    asig_matrix_rec_loop_process(&self->dsp);
}

static int MatrixRecLoop_traverse(MatrixRecLoop *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->matrix);
    Py_VISIT(self->matrix_stream);
    Py_VISIT(self->trig_stream);

    return 0;
}

static int MatrixRecLoop_clear(MatrixRecLoop *self)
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

    asig_matrix_rec_loop_destroy(&self->dsp);
    Py_CLEAR(self->trig_stream);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Py_CLEAR(self->matrix_stream);
    Py_CLEAR(self->matrix);
    Py_CLEAR(self->server);

    return 0;
}

static void MatrixRecLoop_dealloc(MatrixRecLoop *self)
{
    pyo_GC_UNTRACK(self);
    MatrixRecLoop_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *MatrixRecLoop_getServer(MatrixRecLoop *self)
{
    GET_SERVER
}

static PyObject *MatrixRecLoop_getStream(MatrixRecLoop *self)
{
    GET_STREAM
}

static PyObject *MatrixRecLoop_getTriggerStream(MatrixRecLoop *self)
{
    if (!self->trig_stream)
    {
        PyErr_SetString(PyExc_RuntimeError, "Trigger stream is unavailable.");
        return NULL;
    }

    if (!self->trig_stream->owner)
    {
        Py_INCREF(self);
        self->trig_stream->owner = (PyObject *)self;
    }

    Py_INCREF(self->trig_stream);

    return (PyObject *)self->trig_stream;
}

static PyObject *MatrixRecLoop_setMatrix(MatrixRecLoop *self, PyObject *arg)
{
    MatrixStream *next = Asig_GetMatrix(arg);
    if (!next)
    {
        return NULL;
    }

    if (asig_matrix_rec_loop_set_matrix(&self->dsp, next->core) != ASIG_OK)
    {
        Py_DECREF(next);
        PyErr_SetString(PyExc_ValueError, "Invalid recording matrix.");
        return NULL;
    }

    Py_INCREF(arg);
    Py_XSETREF(self->matrix_stream, next);
    Py_XSETREF(self->matrix, arg);
    Py_RETURN_NONE;
}

static PyObject *MatrixRecLoop_setInput(MatrixRecLoop *self, PyObject *arg)
{
    Stream *next = Asig_GetStream(arg, self->dsp.base.bufsize);
    if (!next)
    {
        return NULL;
    }

    if (asig_matrix_rec_loop_set_input(&self->dsp, next->core) != ASIG_OK)
    {
        Py_DECREF(next);
        PyErr_SetString(PyExc_ValueError, "Invalid recording input.");
        return NULL;
    }

    Py_INCREF(arg);
    Py_XSETREF(self->input_stream, next);
    Py_XSETREF(self->input, arg);
    Py_RETURN_NONE;
}

static PyObject *MatrixRecLoop_get_input(MatrixRecLoop *self, void *closure)
{
    (void)closure;
    Py_INCREF(self->input);

    return self->input;
}

static int MatrixRecLoop_set_input(MatrixRecLoop *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a recording connection.");
        return -1;
    }

    PyObject *result = MatrixRecLoop_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MatrixRecLoop_get_matrix(MatrixRecLoop *self, void *closure)
{
    (void)closure;
    Py_INCREF(self->matrix);

    return self->matrix;
}

static int MatrixRecLoop_set_matrix(MatrixRecLoop *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a recording connection.");
        return -1;
    }

    PyObject *result = MatrixRecLoop_setMatrix(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MatrixRecLoop_get_trigger(MatrixRecLoop *self, void *closure)
{
    (void)closure;

    return MatrixRecLoop_getTriggerStream(self);
}

static PyObject *MatrixRecLoop_stop(MatrixRecLoop *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *MatrixRecLoop_play(MatrixRecLoop *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *MatrixRecLoop_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *matrix;
    /* Existing looping recorder constructor keywords. */
    static char *keywords[] = {"input", "matrix", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OO", keywords, &input, &matrix))
    {
        return NULL;
    }

    MatrixRecLoop *self = (MatrixRecLoop *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->matrix_stream = Asig_GetMatrix(matrix);
    if (!self->matrix_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input_stream = Asig_GetStream(input, asig_server_get_buffer_size(server));
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->matrix = Py_NewRef(matrix);
    self->input = Py_NewRef(input);
    if (matrix_writer_error(asig_matrix_rec_loop_init_from_server(
        &self->dsp,
        server,
        self->matrix_stream->core,
        self->input_stream->core,
        NULL
    )) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    PyTypeObject *trigger_type = PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM);
    self->trig_stream = (TriggerStream *)trigger_type->tp_alloc(trigger_type, 0);
    if (!self->trig_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->trig_stream->data = self->dsp.triggers;
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MatrixRecLoop_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Python properties commit native connections before releasing replaced sources. */
static PyGetSetDef MatrixRecLoop_getset[] = {
    {"matrix", (getter)MatrixRecLoop_get_matrix, (setter)MatrixRecLoop_set_matrix, NULL, NULL},
    {"input", (getter)MatrixRecLoop_get_input, (setter)MatrixRecLoop_set_input, NULL, NULL},
    {"trig_stream", (getter)MatrixRecLoop_get_trigger, NULL, NULL, NULL},
    {NULL}
};

/* Python type metadata for the migrated object. */
static PyMemberDef MatrixRecLoop_members[] =
{
    {"server", T_OBJECT_EX, offsetof(MatrixRecLoop, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(MatrixRecLoop, stream), READONLY, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Python type metadata for the migrated object. */
static PyMethodDef MatrixRecLoop_methods[] =
{
    {"getServer", (PyCFunction)MatrixRecLoop_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)MatrixRecLoop_getStream, METH_NOARGS, "Returns stream object."},
    {"_getTriggerStream", (PyCFunction)MatrixRecLoop_getTriggerStream, METH_NOARGS, "Returns trigger stream object."},
    {"setInput", (PyCFunction)MatrixRecLoop_setInput, METH_O, "Replace the recording source."},
    {"setMatrix", (PyCFunction)MatrixRecLoop_setMatrix, METH_O, "Sets a new Matrix."},
    {"play", (PyCFunction)MatrixRecLoop_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)MatrixRecLoop_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {NULL}  /* Sentinel */
};

/* Python type metadata for the migrated object. */
static PyType_Slot MatrixRecLoopType_slots[] =
{
    {Py_tp_dealloc, MatrixRecLoop_dealloc},
    {Py_tp_doc, "MatrixRecLoop objects. Continuously record audio into a matrix with wrap triggers."},
    {Py_tp_traverse, MatrixRecLoop_traverse},
    {Py_tp_clear, MatrixRecLoop_clear},
    {Py_tp_methods, MatrixRecLoop_methods},
    {Py_tp_members, MatrixRecLoop_members},
    {Py_tp_getset, MatrixRecLoop_getset},
    {Py_tp_new, MatrixRecLoop_new},
    {0, NULL}
};

/* Python type metadata for the migrated object. */
static PyType_Spec MatrixRecLoopType_spec =
{
    "_pyo.MatrixRecLoop_base",
    sizeof(MatrixRecLoop),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MatrixRecLoopType_slots
};

PyTypeObject *PyoCreateMatrixRecLoopType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MatrixRecLoopType_spec, NULL);
}

/******************************/
/* MatrixMorph object definition */
/******************************/
/* Prepare immutable owner/stream snapshots from a list before native membership is committed. */
static int matrix_morph_sources(
    PyObject *sources,
    PyObject **objects,
    PyObject **streams,
    const asig_matrix ***descriptors
)
{
    if (!PyList_Check(sources))
    {
        PyErr_SetString(PyExc_TypeError, "MatrixMorph sources must be a list.");

        return -1;
    }

    if (PyList_GET_SIZE(sources) < 2 || PyList_GET_SIZE(sources) > INT_MAX ||
        (size_t)PyList_GET_SIZE(sources) > SIZE_MAX / sizeof(asig_matrix *))
    {
        PyErr_SetString(PyExc_ValueError, "MatrixMorph requires a list of at least two matrix providers.");

        return -1;
    }

    Py_ssize_t count = PyList_GET_SIZE(sources);
    *objects = PyList_AsTuple(sources);
    *streams = PyTuple_New(count);
    *descriptors = PyMem_Malloc((size_t)count * sizeof(**descriptors));
    if (!*objects || !*streams || !*descriptors)
    {
        Py_CLEAR(*objects);
        Py_CLEAR(*streams);
        PyMem_Free(*descriptors);
        *descriptors = NULL;
        PyErr_NoMemory();

        return -1;
    }

    for (Py_ssize_t i = 0; i < count; i++)
    {
        MatrixStream *stream = Asig_GetMatrix(PyTuple_GET_ITEM(*objects, i));
        if (!stream)
        {
            Py_CLEAR(*objects);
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

/* Python resource ownership and prepared native morphing writer. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    PyObject *input;
    Stream *input_stream;
    PyObject *matrix;
    MatrixStream *matrix_stream;
    PyObject *sources;
    PyObject *source_objects;
    PyObject *source_streams;
    asig_matrix_morph dsp;
} MatrixMorph;

static void MatrixMorph_compute_next_data_frame(MatrixMorph *self)
{
    asig_matrix_morph_process(&self->dsp);
}

static int MatrixMorph_traverse(MatrixMorph *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->matrix);
    Py_VISIT(self->matrix_stream);
    Py_VISIT(self->sources);
    Py_VISIT(self->source_objects);
    Py_VISIT(self->source_streams);

    return 0;
}

static int MatrixMorph_clear(MatrixMorph *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_matrix_morph_destroy(&self->dsp);
    Py_CLEAR(self->sources);
    Py_CLEAR(self->source_objects);
    Py_CLEAR(self->source_streams);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Py_CLEAR(self->matrix_stream);
    Py_CLEAR(self->matrix);
    Py_CLEAR(self->server);

    return 0;
}

static void MatrixMorph_dealloc(MatrixMorph *self)
{
    pyo_GC_UNTRACK(self);
    MatrixMorph_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *MatrixMorph_getServer(MatrixMorph *self)
{
    GET_SERVER
}

static PyObject *MatrixMorph_getStream(MatrixMorph *self)
{
    GET_STREAM
}

static PyObject *MatrixMorph_play(MatrixMorph *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *MatrixMorph_stop(MatrixMorph *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *MatrixMorph_setMatrix(MatrixMorph *self, PyObject *arg)
{
    MatrixStream *next = Asig_GetMatrix(arg);
    if (!next)
    {
        return NULL;
    }

    asig_status status = asig_matrix_morph_set_matrix(&self->dsp, next->core);
    if (matrix_writer_error(status) < 0)
    {
        Py_DECREF(next);

        return NULL;
    }

    Py_INCREF(arg);
    Py_XSETREF(self->matrix_stream, next);
    Py_XSETREF(self->matrix, arg);
    Py_RETURN_NONE;
}

static PyObject *MatrixMorph_setInput(MatrixMorph *self, PyObject *arg)
{
    Stream *next = Asig_GetStream(arg, self->dsp.base.bufsize);
    if (!next)
    {
        return NULL;
    }

    if (asig_matrix_morph_set_input(&self->dsp, next->core) != ASIG_OK)
    {
        Py_DECREF(next);
        PyErr_SetString(PyExc_ValueError, "Invalid recording input.");
        return NULL;
    }

    Py_INCREF(arg);
    Py_XSETREF(self->input_stream, next);
    Py_XSETREF(self->input, arg);
    Py_RETURN_NONE;
}

static PyObject *MatrixMorph_get_input(MatrixMorph *self, void *closure)
{
    (void)closure;
    Py_INCREF(self->input);

    return self->input;
}

static int MatrixMorph_set_input(MatrixMorph *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a recording connection.");
        return -1;
    }

    PyObject *result = MatrixMorph_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MatrixMorph_get_matrix(MatrixMorph *self, void *closure)
{
    (void)closure;
    Py_INCREF(self->matrix);

    return self->matrix;
}

static int MatrixMorph_set_matrix(MatrixMorph *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a recording connection.");
        return -1;
    }

    PyObject *result = MatrixMorph_setMatrix(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MatrixMorph_setSources(MatrixMorph *self, PyObject *arg)
{
    PyObject *objects = NULL, *streams = NULL;
    const asig_matrix **descriptors = NULL;
    if (matrix_morph_sources(arg, &objects, &streams, &descriptors) < 0)
    {
        return NULL;
    }

    asig_status status = asig_matrix_morph_set_sources(&self->dsp, descriptors, (size_t)PyTuple_GET_SIZE(objects));
    PyMem_Free(descriptors);
    if (matrix_writer_error(status) < 0)
    {
        Py_DECREF(objects);
        Py_DECREF(streams);

        return NULL;
    }

    Py_XSETREF(self->sources, Py_NewRef(arg));
    Py_XSETREF(self->source_objects, objects);
    Py_XSETREF(self->source_streams, streams);
    Py_RETURN_NONE;
}

static PyObject *MatrixMorph_get_sources(MatrixMorph *self, void *closure)
{
    return Py_NewRef(self->sources);
}

static int MatrixMorph_set_sources(MatrixMorph *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete source connections.");

        return -1;
    }

    PyObject *result = MatrixMorph_setSources(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *MatrixMorph_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *matrix, *sources;
    /* Existing morphing writer constructor keywords. */
    static char *keywords[] = {"input", "matrix", "sources", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OOO", keywords, &input, &matrix, &sources))
    {
        return NULL;
    }

    MatrixMorph *self = (MatrixMorph *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->matrix_stream = Asig_GetMatrix(matrix);
    if (!self->matrix_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input_stream = Asig_GetStream(input, asig_server_get_buffer_size(server));
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    const asig_matrix **descriptors = NULL;
    if (matrix_morph_sources(sources, &self->source_objects, &self->source_streams, &descriptors) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->matrix = Py_NewRef(matrix);
    self->input = Py_NewRef(input);
    self->sources = Py_NewRef(sources);
    asig_status status = asig_matrix_morph_init_from_server(
        &self->dsp,
        server,
        self->matrix_stream->core,
        self->input_stream->core,
        descriptors,
        (size_t)PyTuple_GET_SIZE(self->source_objects),
        NULL
    );
    PyMem_Free(descriptors);
    if (matrix_writer_error(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MatrixMorph_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked morphing writer resource and input properties. */
static PyGetSetDef MatrixMorph_getset[] = {
    {"input", (getter)MatrixMorph_get_input, (setter)MatrixMorph_set_input, NULL, NULL},
    {"matrix", (getter)MatrixMorph_get_matrix, (setter)MatrixMorph_set_matrix, NULL, NULL},
    {"sources", (getter)MatrixMorph_get_sources, (setter)MatrixMorph_set_sources, NULL, NULL},
    {NULL}
};

/* Immutable Python server and stream identities. */
static PyMemberDef MatrixMorph_members[] = {
    {"server", T_OBJECT_EX, offsetof(MatrixMorph, server), READONLY, "Server."},
    {"stream", T_OBJECT_EX, offsetof(MatrixMorph, stream), READONLY, "Stream."},
    {NULL}
};

/* Morphing writer connection and scheduling methods. */
static PyMethodDef MatrixMorph_methods[] = {
    {"getServer", (PyCFunction)MatrixMorph_getServer, METH_NOARGS, "Return the server."},
    {"_getStream", (PyCFunction)MatrixMorph_getStream, METH_NOARGS, "Return the scheduling stream."},
    {"play", (PyCFunction)MatrixMorph_play, METH_VARARGS | METH_KEYWORDS, "Start processing."},
    {"stop", (PyCFunction)MatrixMorph_stop, METH_VARARGS | METH_KEYWORDS, "Stop processing."},
    {"setInput", (PyCFunction)MatrixMorph_setInput, METH_O, "Replace the retained morph control."},
    {"setMatrix", (PyCFunction)MatrixMorph_setMatrix, METH_O, "Prepare a destination connection."},
    {"setSources", (PyCFunction)MatrixMorph_setSources, METH_O, "Snapshot source-list membership."},
    {NULL}
};

/* Python morphing writer lifecycle and constructor. */
static PyType_Slot MatrixMorphType_slots[] = {
    {Py_tp_doc, "Block-rate matrix interpolation between prepared source connections."},
    {Py_tp_dealloc, MatrixMorph_dealloc},
    {Py_tp_traverse, MatrixMorph_traverse},
    {Py_tp_clear, MatrixMorph_clear},
    {Py_tp_getset, MatrixMorph_getset},
    {Py_tp_members, MatrixMorph_members},
    {Py_tp_methods, MatrixMorph_methods},
    {Py_tp_new, MatrixMorph_new},
    {0, NULL}
};

/* Python morphing writer type definition. */
static PyType_Spec MatrixMorphType_spec = {
    "_pyo.MatrixMorph_base", sizeof(MatrixMorph), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, MatrixMorphType_slots
};

PyTypeObject *PyoCreateMatrixMorphType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MatrixMorphType_spec, NULL);
}
