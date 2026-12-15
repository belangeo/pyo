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
#include "matrixmodule.h"
#include "asigmodule.h"

/**************/
/* MatrixPointer object */
/**************/
/* Python lifetime references around the native bilinear matrix reader. */
typedef struct
{
    asig_audio_HEAD
    MatrixStream *matrix;
    AsigParameter x;
    AsigParameter y;
    asig_matrix_pointer dsp;
} MatrixPointer;

static void MatrixPointer_compute_next_data_frame(MatrixPointer *self)
{
    asig_matrix_pointer_process(&self->dsp);
}

static int MatrixPointer_traverse(MatrixPointer *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->matrix);
    Py_VISIT(self->x.object);
    Py_VISIT(self->x.stream);
    Py_VISIT(self->y.object);
    Py_VISIT(self->y.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    return 0;
}

static int MatrixPointer_clear(MatrixPointer *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_matrix_pointer_destroy(&self->dsp);
    Py_CLEAR(self->matrix);
    Asig_ClearParameter(&self->x);
    Asig_ClearParameter(&self->y);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);
    return 0;
}

static void MatrixPointer_dealloc(MatrixPointer *self)
{
    pyo_GC_UNTRACK(self);
    MatrixPointer_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *MatrixPointer_setX(MatrixPointer *self, PyObject *arg);
static PyObject *MatrixPointer_setY(MatrixPointer *self, PyObject *arg);
static PyObject *MatrixPointer_setMul(MatrixPointer *self, PyObject *arg);
static PyObject *MatrixPointer_setAdd(MatrixPointer *self, PyObject *arg);

static PyObject *MatrixPointer_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *matrix, *x, *y, *mul = NULL, *add = NULL;
    static char *keywords[] = {"matrix", "x", "y", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OOO|OO", keywords, &matrix, &x, &y, &mul, &add))
    {
        return NULL;
    }

    MatrixPointer *self = (MatrixPointer *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    self->matrix = Asig_GetMatrix(matrix);
    if (!self->matrix)
    {
        Py_DECREF(self);
        return NULL;
    }

    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    Stream *xs = Asig_GetStream(x, frames);
    if (!xs)
    {
        Py_DECREF(self);
        return NULL;
    }

    Stream *ys = Asig_GetStream(y, frames);
    if (!ys)
    {
        Py_DECREF(xs);
        Py_DECREF(self);
        return NULL;
    }

    self->x.stream = xs;
    self->y.stream = ys;
    Py_INCREF(x);
    self->x.object = x;
    Py_INCREF(y);
    self->y.object = y;
    asig_status status = asig_matrix_pointer_init_from_server(&self->dsp,
        &((Server *)self->server)->dsp, self->matrix->core, xs->core, ys->core, NULL);
    if (status != ASIG_OK)
    {
        if (status == ASIG_OUT_OF_MEMORY)
        {
            PyErr_NoMemory();
        }
        else
        {
            PyErr_SetString(PyExc_ValueError, "Invalid matrix reader configuration.");
        }

        Py_DECREF(self);
        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MatrixPointer_compute_next_data_frame));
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

static PyObject *MatrixPointer_getServer(MatrixPointer *self)
{
    GET_SERVER
}

static PyObject *MatrixPointer_getStream(MatrixPointer *self)
{
    GET_STREAM
}

static PyObject *MatrixPointer_getMatrix(MatrixPointer *self)
{
    Py_INCREF(self->matrix);
    return (PyObject *)self->matrix;
}

static PyObject *MatrixPointer_setMatrix(MatrixPointer *self, PyObject *arg)
{
    MatrixStream *next = Asig_GetMatrix(arg);
    if (!next)
    {
        return NULL;
    }

    if (asig_matrix_pointer_set_matrix(&self->dsp, next->core) != ASIG_OK)
    {
        Py_DECREF(next);
        PyErr_SetString(PyExc_ValueError, "Invalid reading matrix.");
        return NULL;
    }

    Py_XSETREF(self->matrix, next);
    Py_RETURN_NONE;
}

static PyObject *MatrixPointer_setX(MatrixPointer *self, PyObject *arg)
{
    Stream *next = Asig_GetStream(arg, self->dsp.base.bufsize);
    if (!next)
    {
        return NULL;
    }

    if (asig_matrix_pointer_set_x(&self->dsp, next->core) != ASIG_OK)
    {
        Py_DECREF(next);
        PyErr_SetString(PyExc_ValueError, "Invalid coordinate stream.");
        return NULL;
    }

    Py_INCREF(arg);
    AsigParameter previous = self->x;
    self->x.object = arg;
    self->x.stream = next;
    Asig_ClearParameter(&previous);
    Py_RETURN_NONE;
}

static PyObject *MatrixPointer_setY(MatrixPointer *self, PyObject *arg)
{
    Stream *next = Asig_GetStream(arg, self->dsp.base.bufsize);
    if (!next)
    {
        return NULL;
    }

    if (asig_matrix_pointer_set_y(&self->dsp, next->core) != ASIG_OK)
    {
        Py_DECREF(next);
        PyErr_SetString(PyExc_ValueError, "Invalid coordinate stream.");
        return NULL;
    }

    Py_INCREF(arg);
    AsigParameter previous = self->y;
    self->y.object = arg;
    self->y.stream = next;
    Asig_ClearParameter(&previous);
    Py_RETURN_NONE;
}

static PyObject *MatrixPointer_setMul(MatrixPointer *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *MatrixPointer_setDiv(MatrixPointer *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *MatrixPointer_setAdd(MatrixPointer *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *MatrixPointer_setSub(MatrixPointer *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *MatrixPointer_multiply(MatrixPointer *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *MatrixPointer_inplace_multiply(MatrixPointer *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *MatrixPointer_add(MatrixPointer *self, PyObject *arg)
{
    ADD
}

static PyObject *MatrixPointer_inplace_add(MatrixPointer *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *MatrixPointer_sub(MatrixPointer *self, PyObject *arg)
{
    SUB
}

static PyObject *MatrixPointer_inplace_sub(MatrixPointer *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *MatrixPointer_div(MatrixPointer *self, PyObject *arg)
{
    DIV
}

static PyObject *MatrixPointer_inplace_div(MatrixPointer *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *MatrixPointer_play(MatrixPointer *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *MatrixPointer_out(MatrixPointer *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *MatrixPointer_stop(MatrixPointer *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *MatrixPointer_get_x(MatrixPointer *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->x, 0);
}

static int MatrixPointer_set_x(MatrixPointer *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a matrix reader parameter.");
        return -1;
    }

    PyObject *result = MatrixPointer_setX(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *MatrixPointer_get_y(MatrixPointer *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->y, 0);
}

static int MatrixPointer_set_y(MatrixPointer *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a matrix reader parameter.");
        return -1;
    }

    PyObject *result = MatrixPointer_setY(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *MatrixPointer_get_mul(MatrixPointer *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int MatrixPointer_set_mul(MatrixPointer *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a matrix reader parameter.");
        return -1;
    }

    PyObject *result = MatrixPointer_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *MatrixPointer_get_add(MatrixPointer *self, void *closure)
{
    (void)closure;
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int MatrixPointer_set_add(MatrixPointer *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a matrix reader parameter.");
        return -1;
    }

    PyObject *result = MatrixPointer_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

static PyObject *MatrixPointer_get_matrix(MatrixPointer *self, void *closure)
{
    (void)closure;
    return MatrixPointer_getMatrix(self);
}

static int MatrixPointer_set_matrix(MatrixPointer *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a matrix connection.");
        return -1;
    }

    PyObject *result = MatrixPointer_setMatrix(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);
    return 0;
}

/* Python properties expose native state or retained coordinate/arithmetic sources. */
static PyGetSetDef MatrixPointer_getset[] = {
    {"matrix", (getter)MatrixPointer_get_matrix, (setter)MatrixPointer_set_matrix, NULL, NULL},
    {"x", (getter)MatrixPointer_get_x, (setter)MatrixPointer_set_x, NULL, NULL},
    {"y", (getter)MatrixPointer_get_y, (setter)MatrixPointer_set_y, NULL, NULL},
    {"mul", (getter)MatrixPointer_get_mul, (setter)MatrixPointer_set_mul, NULL, NULL},
    {"add", (getter)MatrixPointer_get_add, (setter)MatrixPointer_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for the migrated object. */
static PyMemberDef MatrixPointer_members[] =
{
    {"server", T_OBJECT_EX, offsetof(MatrixPointer, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(MatrixPointer, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Python type metadata for the migrated object. */
static PyMethodDef MatrixPointer_methods[] =
{
    {"getMatrix", (PyCFunction)MatrixPointer_getMatrix, METH_NOARGS, "Returns waveform matrix object."},
    {"getServer", (PyCFunction)MatrixPointer_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)MatrixPointer_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)MatrixPointer_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)MatrixPointer_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)MatrixPointer_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMatrix", (PyCFunction)MatrixPointer_setMatrix, METH_O, "Sets oscillator matrix."},
    {"setX", (PyCFunction)MatrixPointer_setX, METH_O, "Sets reader x."},
    {"setY", (PyCFunction)MatrixPointer_setY, METH_O, "Sets reader y."},
    {"setMul", (PyCFunction)MatrixPointer_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)MatrixPointer_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)MatrixPointer_setSub, METH_O, "Sets oscillator inverse add factor."},
    {"setDiv", (PyCFunction)MatrixPointer_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Python type metadata for the migrated object. */
static PyType_Slot MatrixPointerType_slots[] = {
    {Py_tp_dealloc, MatrixPointer_dealloc},
    {Py_tp_doc, "MatrixPointer objects. Read a waveform matrix with a pointer x."},
    {Py_tp_traverse, MatrixPointer_traverse},
    {Py_tp_clear, MatrixPointer_clear},
    {Py_tp_methods, MatrixPointer_methods},
    {Py_tp_members, MatrixPointer_members},
    {Py_tp_getset, MatrixPointer_getset},
    {Py_tp_new, MatrixPointer_new},
    {Py_nb_add, MatrixPointer_add},
    {Py_nb_subtract, MatrixPointer_sub},
    {Py_nb_multiply, MatrixPointer_multiply},
    {Py_nb_true_divide, MatrixPointer_div},
    {Py_nb_inplace_add, MatrixPointer_inplace_add},
    {Py_nb_inplace_subtract, MatrixPointer_inplace_sub},
    {Py_nb_inplace_multiply, MatrixPointer_inplace_multiply},
    {Py_nb_inplace_true_divide, MatrixPointer_inplace_div},
    {0, NULL}
};

/* Python type metadata for the migrated object. */
static PyType_Spec MatrixPointerType_spec =
{
    "_pyo.MatrixPointer_base",
    sizeof(MatrixPointer),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MatrixPointerType_slots
};

PyTypeObject *PyoCreateMatrixPointerType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MatrixPointerType_spec, NULL);
}
