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
#include <math.h>

#include "structmember.h"
#include "pyomodule.h"
#include "streammodule.h"
#include "servermodule.h"
#include "dummymodule.h"

#include "asigmodule.h"

/* Convert native preparation and connection status into a binding exception. */
static int disto_status(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid distortion configuration or connection.");
    }

    return -1;
}

/* Python source references and owned native disto processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter drive;
    AsigParameter slope;
    asig_disto dsp;
} Disto;

static void Disto_compute_next_data_frame(Disto *self)
{
    asig_disto_process(&self->dsp);
}

static int Disto_traverse(Disto *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->drive.object);
    Py_VISIT(self->drive.stream);
    Py_VISIT(self->slope.object);
    Py_VISIT(self->slope.stream);

    return 0;
}

static int Disto_clear(Disto *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_disto_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->drive);
    Asig_ClearParameter(&self->slope);

    return 0;
}

static void Disto_dealloc(Disto *self)
{
    pyo_GC_UNTRACK(self);
    Disto_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Disto_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *drive = NULL;
    PyObject *slope = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "drive", "slope", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOO",
        keywords,
        &input,
        &drive,
        &slope,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Disto *self = (Disto *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_disto_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        NULL
    );
    if (disto_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Disto_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (drive)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDrive", drive);
    }

    if (slope)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setSlope", slope);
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

static PyObject *Disto_getServer(Disto *self)
{
    GET_SERVER
}

static PyObject *Disto_getStream(Disto *self)
{
    GET_STREAM
}

static PyObject *Disto_setMul(Disto *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Disto_setAdd(Disto *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Disto_setSub(Disto *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Disto_setDiv(Disto *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Disto_play(Disto *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Disto_out(Disto *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Disto_stop(Disto *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Disto_multiply(Disto *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Disto_inplace_multiply(Disto *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Disto_add(Disto *self, PyObject *arg)
{
    ADD
}

static PyObject *Disto_inplace_add(Disto *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Disto_sub(Disto *self, PyObject *arg)
{
    SUB
}

static PyObject *Disto_inplace_sub(Disto *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Disto_div(Disto *self, PyObject *arg)
{
    DIV
}

static PyObject *Disto_inplace_div(Disto *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Disto_getMulAttribute(Disto *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Disto_setMulAttribute(Disto *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Disto_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Disto_getAddAttribute(Disto *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Disto_setAddAttribute(Disto *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Disto_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Disto_getInputAttribute(Disto *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int Disto_setInputAttribute(Disto *self, PyObject *value, void *closure)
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

    if (asig_disto_set_input(&self->dsp, stream->core) != ASIG_OK)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Invalid distortion input connection.");

        return -1;
    }

    PyObject *previous_input = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(value);
    self->input_stream = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);

    return 0;
}

static void Disto_applyDrive(void *context, double value, const asig_stream *source)
{
    asig_disto *self = context;
    asig_status status;
    if (source)
    {
        status = asig_disto_set_drive_stream(self, source);
    }
    else
    {
        status = asig_disto_set_drive(self, value);
    }

    disto_status(status);
}

static PyObject *Disto_setDrive(Disto *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->drive, Disto_applyDrive, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Disto_getDriveAttribute(Disto *self, void *closure)
{
    return Asig_GetParameter(&self->drive, self->dsp.drive);
}

static int Disto_setDriveAttribute(Disto *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete drive.");

        return -1;
    }

    PyObject *result = Disto_setDrive(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Disto_applySlope(void *context, double value, const asig_stream *source)
{
    asig_disto *self = context;
    asig_status status;
    if (source)
    {
        status = asig_disto_set_slope_stream(self, source);
    }
    else
    {
        status = asig_disto_set_slope(self, value);
    }

    disto_status(status);
}

static PyObject *Disto_setSlope(Disto *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->slope, Disto_applySlope, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Disto_getSlopeAttribute(Disto *self, void *closure)
{
    return Asig_GetParameter(&self->slope, self->dsp.slope);
}

static int Disto_setSlopeAttribute(Disto *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete slope.");

        return -1;
    }

    PyObject *result = Disto_setSlope(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef Disto_getset[] =
{
    {"drive", (getter)Disto_getDriveAttribute, (setter)Disto_setDriveAttribute, NULL, NULL},
    {"slope", (getter)Disto_getSlopeAttribute, (setter)Disto_setSlopeAttribute, NULL, NULL},

    {"input", (getter)Disto_getInputAttribute, (setter)Disto_setInputAttribute, NULL, NULL},
    {"mul", (getter)Disto_getMulAttribute, (setter)Disto_setMulAttribute, NULL, NULL},
    {"add", (getter)Disto_getAddAttribute, (setter)Disto_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Distortion PyMemberDef declarations. */
static PyMemberDef Disto_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Disto, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Disto, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Distortion PyMethodDef declarations. */
static PyMethodDef Disto_methods[] =
{
    {"getServer", (PyCFunction)Disto_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Disto_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Disto_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Disto_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Disto_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setDrive", (PyCFunction)Disto_setDrive, METH_O, "Sets distortion drive factor (0 -> 1)."},
    {"setSlope", (PyCFunction)Disto_setSlope, METH_O, "Sets lowpass filter slope factor."},
    {"setMul", (PyCFunction)Disto_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Disto_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Disto_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Disto_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Distortion PyType_Slot declarations. */
static PyType_Slot DistoType_slots[] =
{
    {Py_tp_dealloc, Disto_dealloc},
    {Py_tp_doc, "Disto objects. Arctan distortion."},
    {Py_tp_traverse, Disto_traverse},
    {Py_tp_clear, Disto_clear},
    {Py_tp_methods, Disto_methods},
    {Py_tp_members, Disto_members},
    {Py_tp_getset, Disto_getset},
    {Py_nb_add, Disto_add},
    {Py_nb_subtract, Disto_sub},
    {Py_nb_multiply, Disto_multiply},
    {Py_nb_true_divide, Disto_div},
    {Py_nb_inplace_add, Disto_inplace_add},
    {Py_nb_inplace_subtract, Disto_inplace_sub},
    {Py_nb_inplace_multiply, Disto_inplace_multiply},
    {Py_nb_inplace_true_divide, Disto_inplace_div},
    {Py_tp_new, Disto_new},
    {0, NULL}
};

/* Distortion PyType_Spec declarations. */
static PyType_Spec DistoType_spec =
{
    "_pyo.Disto_base",
    sizeof(Disto),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    DistoType_slots
};

PyTypeObject *PyoCreateDistoType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &DistoType_spec, NULL);
}

/* Python source references and owned native clip processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter min;
    AsigParameter max;
    asig_clip dsp;
} Clip;

static void Clip_compute_next_data_frame(Clip *self)
{
    asig_clip_process(&self->dsp);
}

static int Clip_traverse(Clip *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->min.object);
    Py_VISIT(self->min.stream);
    Py_VISIT(self->max.object);
    Py_VISIT(self->max.stream);

    return 0;
}

static int Clip_clear(Clip *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_clip_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->min);
    Asig_ClearParameter(&self->max);

    return 0;
}

static void Clip_dealloc(Clip *self)
{
    pyo_GC_UNTRACK(self);
    Clip_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Clip_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *min = NULL;
    PyObject *max = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "min", "max", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOO",
        keywords,
        &input,
        &min,
        &max,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Clip *self = (Clip *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_clip_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        NULL
    );
    if (disto_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Clip_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (min)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMin", min);
    }

    if (max)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMax", max);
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

static PyObject *Clip_getServer(Clip *self)
{
    GET_SERVER
}

static PyObject *Clip_getStream(Clip *self)
{
    GET_STREAM
}

static PyObject *Clip_setMul(Clip *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Clip_setAdd(Clip *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Clip_setSub(Clip *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Clip_setDiv(Clip *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Clip_play(Clip *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Clip_out(Clip *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Clip_stop(Clip *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Clip_multiply(Clip *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Clip_inplace_multiply(Clip *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Clip_add(Clip *self, PyObject *arg)
{
    ADD
}

static PyObject *Clip_inplace_add(Clip *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Clip_sub(Clip *self, PyObject *arg)
{
    SUB
}

static PyObject *Clip_inplace_sub(Clip *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Clip_div(Clip *self, PyObject *arg)
{
    DIV
}

static PyObject *Clip_inplace_div(Clip *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Clip_getMulAttribute(Clip *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Clip_setMulAttribute(Clip *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Clip_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Clip_getAddAttribute(Clip *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Clip_setAddAttribute(Clip *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Clip_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Clip_getInputAttribute(Clip *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int Clip_setInputAttribute(Clip *self, PyObject *value, void *closure)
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

    if (asig_clip_set_input(&self->dsp, stream->core) != ASIG_OK)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Invalid distortion input connection.");

        return -1;
    }

    PyObject *previous_input = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(value);
    self->input_stream = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);

    return 0;
}

static void Clip_applyMin(void *context, double value, const asig_stream *source)
{
    asig_clip *self = context;
    asig_status status;
    if (source)
    {
        status = asig_clip_set_min_stream(self, source);
    }
    else
    {
        status = asig_clip_set_min(self, value);
    }

    disto_status(status);
}

static PyObject *Clip_setMin(Clip *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->min, Clip_applyMin, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Clip_getMinAttribute(Clip *self, void *closure)
{
    return Asig_GetParameter(&self->min, self->dsp.min);
}

static int Clip_setMinAttribute(Clip *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete min.");

        return -1;
    }

    PyObject *result = Clip_setMin(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Clip_applyMax(void *context, double value, const asig_stream *source)
{
    asig_clip *self = context;
    asig_status status;
    if (source)
    {
        status = asig_clip_set_max_stream(self, source);
    }
    else
    {
        status = asig_clip_set_max(self, value);
    }

    disto_status(status);
}

static PyObject *Clip_setMax(Clip *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->max, Clip_applyMax, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Clip_getMaxAttribute(Clip *self, void *closure)
{
    return Asig_GetParameter(&self->max, self->dsp.max);
}

static int Clip_setMaxAttribute(Clip *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete max.");

        return -1;
    }

    PyObject *result = Clip_setMax(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef Clip_getset[] =
{
    {"min", (getter)Clip_getMinAttribute, (setter)Clip_setMinAttribute, NULL, NULL},
    {"max", (getter)Clip_getMaxAttribute, (setter)Clip_setMaxAttribute, NULL, NULL},

    {"input", (getter)Clip_getInputAttribute, (setter)Clip_setInputAttribute, NULL, NULL},
    {"mul", (getter)Clip_getMulAttribute, (setter)Clip_setMulAttribute, NULL, NULL},
    {"add", (getter)Clip_getAddAttribute, (setter)Clip_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Distortion PyMemberDef declarations. */
static PyMemberDef Clip_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Clip, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Clip, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Distortion PyMethodDef declarations. */
static PyMethodDef Clip_methods[] =
{
    {"getServer", (PyCFunction)Clip_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Clip_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Clip_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Clip_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Clip_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMin", (PyCFunction)Clip_setMin, METH_O, "Sets the minimum value."},
    {"setMax", (PyCFunction)Clip_setMax, METH_O, "Sets the maximum value."},
    {"setMul", (PyCFunction)Clip_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Clip_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Clip_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Clip_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Distortion PyType_Slot declarations. */
static PyType_Slot ClipType_slots[] =
{
    {Py_tp_dealloc, Clip_dealloc},
    {Py_tp_doc, "Clip objects. Clips a signal to a predefined limit."},
    {Py_tp_traverse, Clip_traverse},
    {Py_tp_clear, Clip_clear},
    {Py_tp_methods, Clip_methods},
    {Py_tp_members, Clip_members},
    {Py_tp_getset, Clip_getset},
    {Py_nb_add, Clip_add},
    {Py_nb_subtract, Clip_sub},
    {Py_nb_multiply, Clip_multiply},
    {Py_nb_true_divide, Clip_div},
    {Py_nb_inplace_add, Clip_inplace_add},
    {Py_nb_inplace_subtract, Clip_inplace_sub},
    {Py_nb_inplace_multiply, Clip_inplace_multiply},
    {Py_nb_inplace_true_divide, Clip_inplace_div},
    {Py_tp_new, Clip_new},
    {0, NULL}
};

/* Distortion PyType_Spec declarations. */
static PyType_Spec ClipType_spec =
{
    "_pyo.Clip_base",
    sizeof(Clip),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    ClipType_slots
};

PyTypeObject *PyoCreateClipType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ClipType_spec, NULL);
}

/* Python source references and owned native mirror processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter min;
    AsigParameter max;
    asig_mirror dsp;
} Mirror;

static void Mirror_compute_next_data_frame(Mirror *self)
{
    asig_mirror_process(&self->dsp);
}

static int Mirror_traverse(Mirror *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->min.object);
    Py_VISIT(self->min.stream);
    Py_VISIT(self->max.object);
    Py_VISIT(self->max.stream);

    return 0;
}

static int Mirror_clear(Mirror *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_mirror_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->min);
    Asig_ClearParameter(&self->max);

    return 0;
}

static void Mirror_dealloc(Mirror *self)
{
    pyo_GC_UNTRACK(self);
    Mirror_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Mirror_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *min = NULL;
    PyObject *max = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "min", "max", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOO",
        keywords,
        &input,
        &min,
        &max,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Mirror *self = (Mirror *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_mirror_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        NULL
    );
    if (disto_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Mirror_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (min)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMin", min);
    }

    if (max)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMax", max);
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

static PyObject *Mirror_getServer(Mirror *self)
{
    GET_SERVER
}

static PyObject *Mirror_getStream(Mirror *self)
{
    GET_STREAM
}

static PyObject *Mirror_setMul(Mirror *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Mirror_setAdd(Mirror *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Mirror_setSub(Mirror *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Mirror_setDiv(Mirror *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Mirror_play(Mirror *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Mirror_out(Mirror *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Mirror_stop(Mirror *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Mirror_multiply(Mirror *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Mirror_inplace_multiply(Mirror *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Mirror_add(Mirror *self, PyObject *arg)
{
    ADD
}

static PyObject *Mirror_inplace_add(Mirror *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Mirror_sub(Mirror *self, PyObject *arg)
{
    SUB
}

static PyObject *Mirror_inplace_sub(Mirror *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Mirror_div(Mirror *self, PyObject *arg)
{
    DIV
}

static PyObject *Mirror_inplace_div(Mirror *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Mirror_getMulAttribute(Mirror *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Mirror_setMulAttribute(Mirror *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Mirror_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Mirror_getAddAttribute(Mirror *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Mirror_setAddAttribute(Mirror *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Mirror_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Mirror_getInputAttribute(Mirror *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int Mirror_setInputAttribute(Mirror *self, PyObject *value, void *closure)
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

    if (asig_mirror_set_input(&self->dsp, stream->core) != ASIG_OK)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Invalid distortion input connection.");

        return -1;
    }

    PyObject *previous_input = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(value);
    self->input_stream = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);

    return 0;
}

static void Mirror_applyMin(void *context, double value, const asig_stream *source)
{
    asig_mirror *self = context;
    asig_status status;
    if (source)
    {
        status = asig_mirror_set_min_stream(self, source);
    }
    else
    {
        status = asig_mirror_set_min(self, value);
    }

    disto_status(status);
}

static PyObject *Mirror_setMin(Mirror *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->min, Mirror_applyMin, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Mirror_getMinAttribute(Mirror *self, void *closure)
{
    return Asig_GetParameter(&self->min, self->dsp.min);
}

static int Mirror_setMinAttribute(Mirror *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete min.");

        return -1;
    }

    PyObject *result = Mirror_setMin(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Mirror_applyMax(void *context, double value, const asig_stream *source)
{
    asig_mirror *self = context;
    asig_status status;
    if (source)
    {
        status = asig_mirror_set_max_stream(self, source);
    }
    else
    {
        status = asig_mirror_set_max(self, value);
    }

    disto_status(status);
}

static PyObject *Mirror_setMax(Mirror *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->max, Mirror_applyMax, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Mirror_getMaxAttribute(Mirror *self, void *closure)
{
    return Asig_GetParameter(&self->max, self->dsp.max);
}

static int Mirror_setMaxAttribute(Mirror *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete max.");

        return -1;
    }

    PyObject *result = Mirror_setMax(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef Mirror_getset[] =
{
    {"min", (getter)Mirror_getMinAttribute, (setter)Mirror_setMinAttribute, NULL, NULL},
    {"max", (getter)Mirror_getMaxAttribute, (setter)Mirror_setMaxAttribute, NULL, NULL},

    {"input", (getter)Mirror_getInputAttribute, (setter)Mirror_setInputAttribute, NULL, NULL},
    {"mul", (getter)Mirror_getMulAttribute, (setter)Mirror_setMulAttribute, NULL, NULL},
    {"add", (getter)Mirror_getAddAttribute, (setter)Mirror_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Distortion PyMemberDef declarations. */
static PyMemberDef Mirror_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Mirror, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Mirror, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Distortion PyMethodDef declarations. */
static PyMethodDef Mirror_methods[] =
{
    {"getServer", (PyCFunction)Mirror_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Mirror_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Mirror_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Mirror_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Mirror_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMin", (PyCFunction)Mirror_setMin, METH_O, "Sets the minimum value."},
    {"setMax", (PyCFunction)Mirror_setMax, METH_O, "Sets the maximum value."},
    {"setMul", (PyCFunction)Mirror_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Mirror_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Mirror_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Mirror_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Distortion PyType_Slot declarations. */
static PyType_Slot MirrorType_slots[] =
{
    {Py_tp_dealloc, Mirror_dealloc},
    {Py_tp_doc, "Mirror objects. Reflects the signal that exceeds the min and max thresholds."},
    {Py_tp_traverse, Mirror_traverse},
    {Py_tp_clear, Mirror_clear},
    {Py_tp_methods, Mirror_methods},
    {Py_tp_members, Mirror_members},
    {Py_tp_getset, Mirror_getset},
    {Py_nb_add, Mirror_add},
    {Py_nb_subtract, Mirror_sub},
    {Py_nb_multiply, Mirror_multiply},
    {Py_nb_true_divide, Mirror_div},
    {Py_nb_inplace_add, Mirror_inplace_add},
    {Py_nb_inplace_subtract, Mirror_inplace_sub},
    {Py_nb_inplace_multiply, Mirror_inplace_multiply},
    {Py_nb_inplace_true_divide, Mirror_inplace_div},
    {Py_tp_new, Mirror_new},
    {0, NULL}
};

/* Distortion PyType_Spec declarations. */
static PyType_Spec MirrorType_spec =
{
    "_pyo.Mirror_base",
    sizeof(Mirror),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MirrorType_slots
};

PyTypeObject *PyoCreateMirrorType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MirrorType_spec, NULL);
}

/* Python source references and owned native wrap processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter min;
    AsigParameter max;
    asig_wrap dsp;
} Wrap;

static void Wrap_compute_next_data_frame(Wrap *self)
{
    asig_wrap_process(&self->dsp);
}

static int Wrap_traverse(Wrap *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->min.object);
    Py_VISIT(self->min.stream);
    Py_VISIT(self->max.object);
    Py_VISIT(self->max.stream);

    return 0;
}

static int Wrap_clear(Wrap *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_wrap_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->min);
    Asig_ClearParameter(&self->max);

    return 0;
}

static void Wrap_dealloc(Wrap *self)
{
    pyo_GC_UNTRACK(self);
    Wrap_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Wrap_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *min = NULL;
    PyObject *max = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "min", "max", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOO",
        keywords,
        &input,
        &min,
        &max,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Wrap *self = (Wrap *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_wrap_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        NULL
    );
    if (disto_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Wrap_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (min)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMin", min);
    }

    if (max)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMax", max);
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

static PyObject *Wrap_getServer(Wrap *self)
{
    GET_SERVER
}

static PyObject *Wrap_getStream(Wrap *self)
{
    GET_STREAM
}

static PyObject *Wrap_setMul(Wrap *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Wrap_setAdd(Wrap *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Wrap_setSub(Wrap *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Wrap_setDiv(Wrap *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Wrap_play(Wrap *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Wrap_out(Wrap *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Wrap_stop(Wrap *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Wrap_multiply(Wrap *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Wrap_inplace_multiply(Wrap *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Wrap_add(Wrap *self, PyObject *arg)
{
    ADD
}

static PyObject *Wrap_inplace_add(Wrap *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Wrap_sub(Wrap *self, PyObject *arg)
{
    SUB
}

static PyObject *Wrap_inplace_sub(Wrap *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Wrap_div(Wrap *self, PyObject *arg)
{
    DIV
}

static PyObject *Wrap_inplace_div(Wrap *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Wrap_getMulAttribute(Wrap *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Wrap_setMulAttribute(Wrap *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Wrap_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Wrap_getAddAttribute(Wrap *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Wrap_setAddAttribute(Wrap *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Wrap_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Wrap_getInputAttribute(Wrap *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int Wrap_setInputAttribute(Wrap *self, PyObject *value, void *closure)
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

    if (asig_wrap_set_input(&self->dsp, stream->core) != ASIG_OK)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Invalid distortion input connection.");

        return -1;
    }

    PyObject *previous_input = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(value);
    self->input_stream = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);

    return 0;
}

static void Wrap_applyMin(void *context, double value, const asig_stream *source)
{
    asig_wrap *self = context;
    asig_status status;
    if (source)
    {
        status = asig_wrap_set_min_stream(self, source);
    }
    else
    {
        status = asig_wrap_set_min(self, value);
    }

    disto_status(status);
}

static PyObject *Wrap_setMin(Wrap *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->min, Wrap_applyMin, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Wrap_getMinAttribute(Wrap *self, void *closure)
{
    return Asig_GetParameter(&self->min, self->dsp.min);
}

static int Wrap_setMinAttribute(Wrap *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete min.");

        return -1;
    }

    PyObject *result = Wrap_setMin(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Wrap_applyMax(void *context, double value, const asig_stream *source)
{
    asig_wrap *self = context;
    asig_status status;
    if (source)
    {
        status = asig_wrap_set_max_stream(self, source);
    }
    else
    {
        status = asig_wrap_set_max(self, value);
    }

    disto_status(status);
}

static PyObject *Wrap_setMax(Wrap *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->max, Wrap_applyMax, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Wrap_getMaxAttribute(Wrap *self, void *closure)
{
    return Asig_GetParameter(&self->max, self->dsp.max);
}

static int Wrap_setMaxAttribute(Wrap *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete max.");

        return -1;
    }

    PyObject *result = Wrap_setMax(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef Wrap_getset[] =
{
    {"min", (getter)Wrap_getMinAttribute, (setter)Wrap_setMinAttribute, NULL, NULL},
    {"max", (getter)Wrap_getMaxAttribute, (setter)Wrap_setMaxAttribute, NULL, NULL},

    {"input", (getter)Wrap_getInputAttribute, (setter)Wrap_setInputAttribute, NULL, NULL},
    {"mul", (getter)Wrap_getMulAttribute, (setter)Wrap_setMulAttribute, NULL, NULL},
    {"add", (getter)Wrap_getAddAttribute, (setter)Wrap_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Distortion PyMemberDef declarations. */
static PyMemberDef Wrap_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Wrap, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Wrap, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Distortion PyMethodDef declarations. */
static PyMethodDef Wrap_methods[] =
{
    {"getServer", (PyCFunction)Wrap_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Wrap_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Wrap_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Wrap_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Wrap_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMin", (PyCFunction)Wrap_setMin, METH_O, "Sets the minimum value."},
    {"setMax", (PyCFunction)Wrap_setMax, METH_O, "Sets the maximum value."},
    {"setMul", (PyCFunction)Wrap_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Wrap_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Wrap_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Wrap_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Distortion PyType_Slot declarations. */
static PyType_Slot WrapType_slots[] =
{
    {Py_tp_dealloc, Wrap_dealloc},
    {Py_tp_doc, "Wrap objects. Wraps-around the signal that exceeds the min and max thresholds."},
    {Py_tp_traverse, Wrap_traverse},
    {Py_tp_clear, Wrap_clear},
    {Py_tp_methods, Wrap_methods},
    {Py_tp_members, Wrap_members},
    {Py_tp_getset, Wrap_getset},
    {Py_nb_add, Wrap_add},
    {Py_nb_subtract, Wrap_sub},
    {Py_nb_multiply, Wrap_multiply},
    {Py_nb_true_divide, Wrap_div},
    {Py_nb_inplace_add, Wrap_inplace_add},
    {Py_nb_inplace_subtract, Wrap_inplace_sub},
    {Py_nb_inplace_multiply, Wrap_inplace_multiply},
    {Py_nb_inplace_true_divide, Wrap_inplace_div},
    {Py_tp_new, Wrap_new},
    {0, NULL}
};

/* Distortion PyType_Spec declarations. */
static PyType_Spec WrapType_spec =
{
    "_pyo.Wrap_base",
    sizeof(Wrap),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    WrapType_slots
};

PyTypeObject *PyoCreateWrapType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &WrapType_spec, NULL);
}

/* Python source references and owned native degrade processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter bit_depth;
    AsigParameter sr_scale;
    asig_degrade dsp;
} Degrade;

static void Degrade_compute_next_data_frame(Degrade *self)
{
    asig_degrade_process(&self->dsp);
}

static int Degrade_traverse(Degrade *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->bit_depth.object);
    Py_VISIT(self->bit_depth.stream);
    Py_VISIT(self->sr_scale.object);
    Py_VISIT(self->sr_scale.stream);

    return 0;
}

static int Degrade_clear(Degrade *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_degrade_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->bit_depth);
    Asig_ClearParameter(&self->sr_scale);

    return 0;
}

static void Degrade_dealloc(Degrade *self)
{
    pyo_GC_UNTRACK(self);
    Degrade_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Degrade_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *bitdepth = NULL;
    PyObject *srscale = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "bitdepth", "srscale", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOO",
        keywords,
        &input,
        &bitdepth,
        &srscale,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Degrade *self = (Degrade *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_degrade_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        NULL
    );
    if (disto_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Degrade_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (bitdepth)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setBitdepth", bitdepth);
    }

    if (srscale)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setSrscale", srscale);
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

static PyObject *Degrade_getServer(Degrade *self)
{
    GET_SERVER
}

static PyObject *Degrade_getStream(Degrade *self)
{
    GET_STREAM
}

static PyObject *Degrade_setMul(Degrade *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Degrade_setAdd(Degrade *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Degrade_setSub(Degrade *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Degrade_setDiv(Degrade *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Degrade_play(Degrade *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Degrade_out(Degrade *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Degrade_stop(Degrade *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Degrade_multiply(Degrade *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Degrade_inplace_multiply(Degrade *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Degrade_add(Degrade *self, PyObject *arg)
{
    ADD
}

static PyObject *Degrade_inplace_add(Degrade *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Degrade_sub(Degrade *self, PyObject *arg)
{
    SUB
}

static PyObject *Degrade_inplace_sub(Degrade *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Degrade_div(Degrade *self, PyObject *arg)
{
    DIV
}

static PyObject *Degrade_inplace_div(Degrade *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Degrade_getMulAttribute(Degrade *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Degrade_setMulAttribute(Degrade *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Degrade_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Degrade_getAddAttribute(Degrade *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Degrade_setAddAttribute(Degrade *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Degrade_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Degrade_getInputAttribute(Degrade *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int Degrade_setInputAttribute(Degrade *self, PyObject *value, void *closure)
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

    if (asig_degrade_set_input(&self->dsp, stream->core) != ASIG_OK)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Invalid distortion input connection.");

        return -1;
    }

    PyObject *previous_input = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(value);
    self->input_stream = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);

    return 0;
}

static void Degrade_applyBitdepth(void *context, double value, const asig_stream *source)
{
    asig_degrade *self = context;
    asig_status status;
    if (source)
    {
        status = asig_degrade_set_bit_depth_stream(self, source);
    }
    else
    {
        status = asig_degrade_set_bit_depth(self, value);
    }

    disto_status(status);
}

static PyObject *Degrade_setBitdepth(Degrade *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->bit_depth, Degrade_applyBitdepth, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Degrade_getBitdepthAttribute(Degrade *self, void *closure)
{
    return Asig_GetParameter(&self->bit_depth, self->dsp.bit_depth);
}

static int Degrade_setBitdepthAttribute(Degrade *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete bitdepth.");

        return -1;
    }

    PyObject *result = Degrade_setBitdepth(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Degrade_applySrscale(void *context, double value, const asig_stream *source)
{
    asig_degrade *self = context;
    asig_status status;
    if (source)
    {
        status = asig_degrade_set_sr_scale_stream(self, source);
    }
    else
    {
        status = asig_degrade_set_sr_scale(self, value);
    }

    disto_status(status);
}

static PyObject *Degrade_setSrscale(Degrade *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->sr_scale, Degrade_applySrscale, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Degrade_getSrscaleAttribute(Degrade *self, void *closure)
{
    return Asig_GetParameter(&self->sr_scale, self->dsp.sr_scale);
}

static int Degrade_setSrscaleAttribute(Degrade *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete srscale.");

        return -1;
    }

    PyObject *result = Degrade_setSrscale(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef Degrade_getset[] =
{
    {"bitdepth", (getter)Degrade_getBitdepthAttribute, (setter)Degrade_setBitdepthAttribute, NULL, NULL},
    {"srscale", (getter)Degrade_getSrscaleAttribute, (setter)Degrade_setSrscaleAttribute, NULL, NULL},

    {"input", (getter)Degrade_getInputAttribute, (setter)Degrade_setInputAttribute, NULL, NULL},
    {"mul", (getter)Degrade_getMulAttribute, (setter)Degrade_setMulAttribute, NULL, NULL},
    {"add", (getter)Degrade_getAddAttribute, (setter)Degrade_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Distortion PyMemberDef declarations. */
static PyMemberDef Degrade_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Degrade, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Degrade, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Distortion PyMethodDef declarations. */
static PyMethodDef Degrade_methods[] =
{
    {"getServer", (PyCFunction)Degrade_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Degrade_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Degrade_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Degrade_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Degrade_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setBitdepth", (PyCFunction)Degrade_setBitdepth, METH_O, "Sets the bitdepth value."},
    {"setSrscale", (PyCFunction)Degrade_setSrscale, METH_O, "Sets the srscale value."},
    {"setMul", (PyCFunction)Degrade_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Degrade_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Degrade_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Degrade_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Distortion PyType_Slot declarations. */
static PyType_Slot DegradeType_slots[] =
{
    {Py_tp_dealloc, Degrade_dealloc},
    {Py_tp_doc, "Degrade objects. Applies different bitdepth and sr on a signal."},
    {Py_tp_traverse, Degrade_traverse},
    {Py_tp_clear, Degrade_clear},
    {Py_tp_methods, Degrade_methods},
    {Py_tp_members, Degrade_members},
    {Py_tp_getset, Degrade_getset},
    {Py_nb_add, Degrade_add},
    {Py_nb_subtract, Degrade_sub},
    {Py_nb_multiply, Degrade_multiply},
    {Py_nb_true_divide, Degrade_div},
    {Py_nb_inplace_add, Degrade_inplace_add},
    {Py_nb_inplace_subtract, Degrade_inplace_sub},
    {Py_nb_inplace_multiply, Degrade_inplace_multiply},
    {Py_nb_inplace_true_divide, Degrade_inplace_div},
    {Py_tp_new, Degrade_new},
    {0, NULL}
};

/* Distortion PyType_Spec declarations. */
static PyType_Spec DegradeType_spec =
{
    "_pyo.Degrade_base",
    sizeof(Degrade),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    DegradeType_slots
};

PyTypeObject *PyoCreateDegradeType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &DegradeType_spec, NULL);
}

/* Python source references and owned native min processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter comp;
    asig_min dsp;
} Min;

static void Min_compute_next_data_frame(Min *self)
{
    asig_min_process(&self->dsp);
}

static int Min_traverse(Min *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->comp.object);
    Py_VISIT(self->comp.stream);

    return 0;
}

static int Min_clear(Min *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_min_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->comp);

    return 0;
}

static void Min_dealloc(Min *self)
{
    pyo_GC_UNTRACK(self);
    Min_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Min_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *comp = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "comp", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOO",
        keywords,
        &input,
        &comp,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Min *self = (Min *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_min_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        NULL
    );
    if (disto_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Min_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (comp)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setComp", comp);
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

static PyObject *Min_getServer(Min *self)
{
    GET_SERVER
}

static PyObject *Min_getStream(Min *self)
{
    GET_STREAM
}

static PyObject *Min_setMul(Min *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Min_setAdd(Min *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Min_setSub(Min *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Min_setDiv(Min *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Min_play(Min *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Min_out(Min *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Min_stop(Min *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Min_multiply(Min *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Min_inplace_multiply(Min *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Min_add(Min *self, PyObject *arg)
{
    ADD
}

static PyObject *Min_inplace_add(Min *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Min_sub(Min *self, PyObject *arg)
{
    SUB
}

static PyObject *Min_inplace_sub(Min *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Min_div(Min *self, PyObject *arg)
{
    DIV
}

static PyObject *Min_inplace_div(Min *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Min_getMulAttribute(Min *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Min_setMulAttribute(Min *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Min_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Min_getAddAttribute(Min *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Min_setAddAttribute(Min *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Min_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Min_getInputAttribute(Min *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int Min_setInputAttribute(Min *self, PyObject *value, void *closure)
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

    if (asig_min_set_input(&self->dsp, stream->core) != ASIG_OK)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Invalid distortion input connection.");

        return -1;
    }

    PyObject *previous_input = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(value);
    self->input_stream = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);

    return 0;
}

static void Min_applyComp(void *context, double value, const asig_stream *source)
{
    asig_min *self = context;
    asig_status status;
    if (source)
    {
        status = asig_min_set_comp_stream(self, source);
    }
    else
    {
        status = asig_min_set_comp(self, value);
    }

    disto_status(status);
}

static PyObject *Min_setComp(Min *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->comp, Min_applyComp, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Min_getCompAttribute(Min *self, void *closure)
{
    return Asig_GetParameter(&self->comp, self->dsp.comp);
}

static int Min_setCompAttribute(Min *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete comp.");

        return -1;
    }

    PyObject *result = Min_setComp(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef Min_getset[] =
{
    {"comp", (getter)Min_getCompAttribute, (setter)Min_setCompAttribute, NULL, NULL},

    {"input", (getter)Min_getInputAttribute, (setter)Min_setInputAttribute, NULL, NULL},
    {"mul", (getter)Min_getMulAttribute, (setter)Min_setMulAttribute, NULL, NULL},
    {"add", (getter)Min_getAddAttribute, (setter)Min_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Distortion PyMemberDef declarations. */
static PyMemberDef Min_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Min, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Min, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Distortion PyMethodDef declarations. */
static PyMethodDef Min_methods[] =
{
    {"getServer", (PyCFunction)Min_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Min_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Min_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Min_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Min_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setComp", (PyCFunction)Min_setComp, METH_O, "Sets comparator."},
    {"setMul", (PyCFunction)Min_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Min_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Min_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Min_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Distortion PyType_Slot declarations. */
static PyType_Slot MinType_slots[] =
{
    {Py_tp_dealloc, Min_dealloc},
    {Py_tp_doc, "Min objects. Outputs the minimum of two values."},
    {Py_tp_traverse, Min_traverse},
    {Py_tp_clear, Min_clear},
    {Py_tp_methods, Min_methods},
    {Py_tp_members, Min_members},
    {Py_tp_getset, Min_getset},
    {Py_nb_add, Min_add},
    {Py_nb_subtract, Min_sub},
    {Py_nb_multiply, Min_multiply},
    {Py_nb_true_divide, Min_div},
    {Py_nb_inplace_add, Min_inplace_add},
    {Py_nb_inplace_subtract, Min_inplace_sub},
    {Py_nb_inplace_multiply, Min_inplace_multiply},
    {Py_nb_inplace_true_divide, Min_inplace_div},
    {Py_tp_new, Min_new},
    {0, NULL}
};

/* Distortion PyType_Spec declarations. */
static PyType_Spec MinType_spec =
{
    "_pyo.Min_base",
    sizeof(Min),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MinType_slots
};

PyTypeObject *PyoCreateMinType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MinType_spec, NULL);
}

/* Python source references and owned native max processor. */
typedef struct
{
    asig_audio_HEAD
    PyObject *input;
    Stream *input_stream;
    AsigParameter comp;
    asig_max dsp;
} Max;

static void Max_compute_next_data_frame(Max *self)
{
    asig_max_process(&self->dsp);
}

static int Max_traverse(Max *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->input);
    Py_VISIT(self->input_stream);
    Py_VISIT(self->comp.object);
    Py_VISIT(self->comp.stream);

    return 0;
}

static int Max_clear(Max *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_max_destroy(&self->dsp);
    Py_CLEAR(self->server);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->input_stream);
    Py_CLEAR(self->input);
    Asig_ClearParameter(&self->comp);

    return 0;
}

static void Max_dealloc(Max *self)
{
    pyo_GC_UNTRACK(self);
    Max_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Max_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input;
    PyObject *comp = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;

    /* Public constructor keyword order. */
    static char *keywords[] = {"input", "comp", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOO",
        keywords,
        &input,
        &comp,
        &mul,
        &add
    ))
    {
        return NULL;
    }

    Max *self = (Max *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    int frames = asig_server_get_buffer_size(&((Server *)self->server)->dsp);
    self->input_stream = Asig_GetStream(input, frames);
    if (!self->input_stream)
    {
        Py_DECREF(self);

        return NULL;
    }

    self->input = Py_NewRef(input);
    asig_status status = asig_max_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        self->input_stream->core,
        NULL
    );
    if (disto_status(status) < 0)
    {
        Py_DECREF(self);

        return NULL;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Max_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    if (comp)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setComp", comp);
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

static PyObject *Max_getServer(Max *self)
{
    GET_SERVER
}

static PyObject *Max_getStream(Max *self)
{
    GET_STREAM
}

static PyObject *Max_setMul(Max *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Max_setAdd(Max *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Max_setSub(Max *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Max_setDiv(Max *self, PyObject *arg)
{
    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Max_play(Max *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 0);
}

static PyObject *Max_out(Max *self, PyObject *args, PyObject *kwds)
{
    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static PyObject *Max_stop(Max *self, PyObject *args, PyObject *kwds)
{
    return Asig_Stop(&self->dsp.base, args, kwds);
}

static PyObject *Max_multiply(Max *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Max_inplace_multiply(Max *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Max_add(Max *self, PyObject *arg)
{
    ADD
}

static PyObject *Max_inplace_add(Max *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Max_sub(Max *self, PyObject *arg)
{
    SUB
}

static PyObject *Max_inplace_sub(Max *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Max_div(Max *self, PyObject *arg)
{
    DIV
}

static PyObject *Max_inplace_div(Max *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Max_getMulAttribute(Max *self, void *closure)
{
    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Max_setMulAttribute(Max *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete mul.");

        return -1;
    }

    PyObject *result = Max_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Max_getAddAttribute(Max *self, void *closure)
{
    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Max_setAddAttribute(Max *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete add.");

        return -1;
    }

    PyObject *result = Max_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Max_getInputAttribute(Max *self, void *closure)
{
    return Py_NewRef(self->input);
}

static int Max_setInputAttribute(Max *self, PyObject *value, void *closure)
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

    if (asig_max_set_input(&self->dsp, stream->core) != ASIG_OK)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Invalid distortion input connection.");

        return -1;
    }

    PyObject *previous_input = self->input;
    Stream *previous_stream = self->input_stream;
    self->input = Py_NewRef(value);
    self->input_stream = stream;
    Py_XDECREF(previous_stream);
    Py_XDECREF(previous_input);

    return 0;
}

static void Max_applyComp(void *context, double value, const asig_stream *source)
{
    asig_max *self = context;
    asig_status status;
    if (source)
    {
        status = asig_max_set_comp_stream(self, source);
    }
    else
    {
        status = asig_max_set_comp(self, value);
    }

    disto_status(status);
}

static PyObject *Max_setComp(Max *self, PyObject *arg)
{
    return Asig_SetParameter(arg, &self->comp, Max_applyComp, &self->dsp, self->dsp.base.bufsize);
}

static PyObject *Max_getCompAttribute(Max *self, void *closure)
{
    return Asig_GetParameter(&self->comp, self->dsp.comp);
}

static int Max_setCompAttribute(Max *self, PyObject *value, void *closure)
{
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete comp.");

        return -1;
    }

    PyObject *result = Max_setComp(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Native-backed input/control and arithmetic properties. */
static PyGetSetDef Max_getset[] =
{
    {"comp", (getter)Max_getCompAttribute, (setter)Max_setCompAttribute, NULL, NULL},

    {"input", (getter)Max_getInputAttribute, (setter)Max_setInputAttribute, NULL, NULL},
    {"mul", (getter)Max_getMulAttribute, (setter)Max_setMulAttribute, NULL, NULL},
    {"add", (getter)Max_getAddAttribute, (setter)Max_setAddAttribute, NULL, NULL},
    {NULL}
};

/* Distortion PyMemberDef declarations. */
static PyMemberDef Max_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Max, server), 0, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Max, stream), 0, "Stream object."},
    {NULL}  /* Sentinel */
};

/* Distortion PyMethodDef declarations. */
static PyMethodDef Max_methods[] =
{
    {"getServer", (PyCFunction)Max_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Max_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Max_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Max_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Max_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setComp", (PyCFunction)Max_setComp, METH_O, "Sets comparator."},
    {"setMul", (PyCFunction)Max_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Max_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Max_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Max_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /* Sentinel */
};

/* Distortion PyType_Slot declarations. */
static PyType_Slot MaxType_slots[] =
{
    {Py_tp_dealloc, Max_dealloc},
    {Py_tp_doc, "Max objects. Outputs the Maximum of two values."},
    {Py_tp_traverse, Max_traverse},
    {Py_tp_clear, Max_clear},
    {Py_tp_methods, Max_methods},
    {Py_tp_members, Max_members},
    {Py_tp_getset, Max_getset},
    {Py_nb_add, Max_add},
    {Py_nb_subtract, Max_sub},
    {Py_nb_multiply, Max_multiply},
    {Py_nb_true_divide, Max_div},
    {Py_nb_inplace_add, Max_inplace_add},
    {Py_nb_inplace_subtract, Max_inplace_sub},
    {Py_nb_inplace_multiply, Max_inplace_multiply},
    {Py_nb_inplace_true_divide, Max_inplace_div},
    {Py_tp_new, Max_new},
    {0, NULL}
};

/* Distortion PyType_Spec declarations. */
static PyType_Spec MaxType_spec =
{
    "_pyo.Max_base",
    sizeof(Max),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MaxType_slots
};

PyTypeObject *PyoCreateMaxType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MaxType_spec, NULL);
}
